; ============================================================================
; avif.inc - AVIF maison phase 1 (v26, 2026-12-23) : conteneur ISOBMFF +
; parseur OBU AV1 (sequence header, frame header intra complet jusqu'a
; film_grain_params, localisation des tuiles). AUCUN pixel decode a ce
; stade : le dispatch journalise les parametres puis placeholder raison=7.
; 100% assembleur x64, aucune librairie, aucun appel externe : ce fichier
; est inclus tel quel dans main.asm (Windows) et dans le harnais Linux
; tests/avif/harness_avif.asm. Toutes les lectures sur donnees non
; fiables sont bornees avant acces memoire ; aucune boucle non bornee ;
; aucun etat global (tout dans la structure info fournie par l'appelant,
; donc thread-safe entre les 4 workers).
;
; API :
;   AvifIsAvif(rcx=buf, rdx=len) -> eax 1 si ftyp avec brand avif/avis
;     (major ou compatible), 0 sinon. Lecture bornee a la boite ftyp.
;   AvifParse(rcx=buf, rdx=len, r8=info[AV_INFO_SIZE]) -> eax = code :
;     0 ok, 1 arguments/trop court, 2 ftyp/brand, 3 bornes de boites,
;     4 meta absent, 5 item primaire absent, 6 iloc, 7 extents non
;     contigus ou externes (refus propre documente), 8 av1C/ispe
;     invalide, 9 en-tete OBU/LEB128, 10 sequence header, 11 frame
;     header, 12 tile group, 13 trailing bits/alignement,
;     14 non supporte (construction_method 2 ou inconnu).
;   La structure info est mise a zero par AvifParse (8192 octets,
;   v55 grain : 4096..4335 parametres film grain, voir plus bas).
;   En cas d'erreur, les champs deja remplis restent lisibles (diagnostic).
;   v27 : code 3 = bornes de boites ; le champ fautif est journalise via
;   le diagnostic info+3864 (type fourcc brut), +3872 pos q, +3880 taille
;   declaree q, +3888 fin parente q (rempli par AvBoxHdr). Padding final
;   de 1 a 7 octets (< un en-tete de boite) tolere en fin de fichier et
;   en fin de boite parente (meta/iinf/iref/iprp/ipco) : certains CDN
;   ajoutent un bourrage ; avant v27 c'etait un refus code 3 sec.
;
; Structure info (dwords sauf mention q) - parametres pour les phases
; suivantes (entropie/intra/transforms/filtres/couleur) :
;    0 status            4 major_brand (fourcc brut)
;    8 width            12 height          (ispe, sinon frame/max seq)
;   16 depth            20 chroma (0 mono,1 4:2:0,2 4:2:2,3 4:4:4,4 4:4:0)
;   24 seq_profile      28 seq_level       32 seq_tier
;   36 primary_item_id  40 item_type       44 extent_count
;   48 item_off q       56 item_len q      (donnees AV1 item primaire,
;                                           extraction byte-exacte)
;   64 alpha_item_id    68 construction_method
;   72 obu_count        76 obu_mask (bit par type d'OBU vu)
;   80 seq_seen         84 frame_seen
;   88 frame_w          92 frame_h         96 render_w   100 render_h
;  104 upscaled_w      108 superres_denom (8 = pas de superres)
;  112 tile_cols       116 tile_rows      120 tile_cols_log2
;  124 tile_rows_log2  128 ctx_update_tile_id  132 tile_size_bytes
;  136 show_frame      140 frame_type     144 allow_screen_content_tools
;  148 force_integer_mv 152 subsampling_x 156 subsampling_y 160 mono
;  164 color_primaries 168 transfer       172 matrix    176 full_range
;  180 chroma_sample_position 184 still_picture 188 reduced_still
;  192 frame_id_numbers_present 196 max_frame_w 200 max_frame_h
;  204 frame_width_bits 208 frame_height_bits 212 frame_size_override
;  216 show_existing   220 base_q_idx     224 coded_lossless
;  228 all_lossless    232 allow_intrabc  236 disable_cdf_update
;  240 primary_ref_frame 244 refresh_frame_flags 248 order_hint
;  252 error_resilient 256 uniform_tile_spacing 260 use_128x128_sb
;  264 enable_cdef     268 enable_restoration 272 enable_superres
;  276 film_grain_params_present 280 apply_grain 284 segmentation_enabled
;  288 delta_q_present 292 tx_mode (0 only4x4,1 largest,2 select)
;  296 reference_select 300 skip_mode_present 304 allow_warped_motion
;  308 reduced_tx_set  312 num_planes     316 separate_uv_delta_q
;  320 order_hint_bits 324 enable_order_hint 328 enable_warped (seq)
;  332 seq_force_screen_content_tools (2=select) 336 seq_force_integer_mv
;  340 ispe_w          344 ispe_h         348 alpha_extent_count
;  352 has_av1c        356 has_ispe       360 colr_type 364 pixi_depth
;  368 tile_start      372 tile_end       376 tiles_located
;  380 header_bytes_frame (frame OBU)     384 tg_off q  392 tg_len q
;  400 alpha_off q     408 alpha_len q    416 alpha_ispe_w 420 alpha_ispe_h
;  424 frame_non_intra (1 = 1ere frame inter : parametres non extraits)
;  428 av1c_depth      432 av1c_chroma    436 hdlr handler_type
;  440 item_count      444 prop_count     448 tiles_total (cols*rows)
;  452 showable_frame  456 av1c_config_off q 464 av1c_config_len q
;  472 enable_ref_frame_mvs 476 enable_filter_intra+edge (bits 0/1)
;  480 delta_frame_id_length_minus_2 484 additional_frame_id_length_minus_1
;  488 decoder_model_info_present 492 equal_picture_interval
;  496 buffer_removal_time_length_minus_1
;  500 frame_presentation_time_length_minus_1 504 operating_points_cnt_m1
;  508 buffer_delay_length_minus_1
;  512 delta_q[5] (y_dc,u_dc,u_ac,v_dc,v_ac) signes
;  532 using_qmatrix   536 qm_y 540 qm_u 544 qm_v
;  548 loop_filter_level[4] 564 lf_sharpness 568 lf_delta_enabled
;  572 cdef_damping    576 cdef_bits
;  580 cdef_strengths[8][4] dwords (y_pri,y_sec,uv_pri,uv_sec)
;  708 lr_type[3] (remappe) 720 lr_unit_shift 724 lr_uv_shift 728 uses_lr
;  732 seg_update_map  736 seg_temporal_update 740 seg_update_data
;  744 seg_feature_data[8][8] dwords signes (clippees)
; 1000 seg_feature_enabled[64] octets
; 1064 tiles[32] : paires (off q, len q) relatives aux donnees de l'item
;      (32 premieres tuiles ; tiles_located compte le total localise)
; 1576 mi_col_starts[65] dwords   1836 mi_row_starts[65] dwords
; 2096..3911 zone de travail interne (bit reader, operating points,
;      table proprietes ipco[32], table items[64]) - ne pas lire.
; 3912 lf_ref_deltas[8] signes (defauts spec [1,0,0,0,-1,0,-1,-1]
;      avant update ; exacts si primary_ref=7/lossless, seuls cas
;      acceptes par avif3)  3944 lf_mode_deltas[2] signes
; 3952 delta_lf_present 3956 delta_lf_res 3960 delta_lf_multi
; 3964 lf_delta_update  3968 delta_q_res   (v50 deblock)
; 4096..4335 film grain (v55, spec 5.11.40 film_grain_params) :
;   4096 grain_seed 4100 update_grain 4104 num_y_points
;   4108 num_cb_points 4112 num_cr_points
;   4116 chroma_scaling_from_luma 4120 grain_scaling_minus_8
;   4124 ar_coeff_lag 4128 ar_coeff_shift_minus_6
;   4132 grain_scale_shift 4136 cb_mult 4140 cb_luma_mult
;   4144 cb_offset 4148 cr_mult 4152 cr_luma_mult 4156 cr_offset
;   4160 overlap_flag 4164 clip_to_restricted_range
;   4168 grain_valid (1 = parametres complets et conformes :
;   num_y<=14, num_cb/cr<=10, x strictement croissants, 4:2:0
;   cb/cr tous deux nuls ou non ; sinon refus propre couverture)
;   4180 point_y_value[14] octets, 4194 point_y_scaling[14]
;   4208 point_cb_value[10], 4218 point_cb_scaling[10]
;   4228 point_cr_value[10], 4238 point_cr_scaling[10]
;   4248 ar_coeffs_y_plus_128[24], 4272 ar_coeffs_cb[25],
;   4297 ar_coeffs_cr[25] (octets bruts, -128 a l'usage)
; ============================================================================

%define AV_INFO_SIZE 8192 ; v55 grain (etait 4096)
%define AV_STATUS 0
%define AV_MAJOR 4
%define AV_WIDTH 8
%define AV_HEIGHT 12
%define AV_DEPTH 16
%define AV_CHROMA 20
%define AV_PROFILE 24
%define AV_LEVEL 28
%define AV_TIER 32
%define AV_PRIMARY_ID 36
%define AV_ITEM_TYPE 40
%define AV_EXTENT_COUNT 44
%define AV_ITEM_OFF 48
%define AV_ITEM_LEN 56
%define AV_ALPHA_ID 64
%define AV_CONSTRUCTION 68
%define AV_OBU_COUNT 72
%define AV_OBU_MASK 76
%define AV_SEQ_SEEN 80
%define AV_FRAME_SEEN 84
%define AV_FRAME_W 88
%define AV_FRAME_H 92
%define AV_RENDER_W 96
%define AV_RENDER_H 100
%define AV_UPSCALED_W 104
%define AV_SUPERRES_DENOM 108
%define AV_TILE_COLS 112
%define AV_TILE_ROWS 116
%define AV_TILE_COLS_LOG2 120
%define AV_TILE_ROWS_LOG2 124
%define AV_CTX_TILE_ID 128
%define AV_TILE_SIZE_BYTES 132
%define AV_SHOW_FRAME 136
%define AV_FRAME_TYPE 140
%define AV_ALLOW_SCT 144
%define AV_FORCE_INT_MV 148
%define AV_SUBSX 152
%define AV_SUBSY 156
%define AV_MONO 160
%define AV_CP 164
%define AV_TC 168
%define AV_MC 172
%define AV_FULL_RANGE 176
%define AV_CSP 180
%define AV_STILL 184
%define AV_REDUCED 188
%define AV_FRAME_ID_PRESENT 192
%define AV_MAX_FRAME_W 196
%define AV_MAX_FRAME_H 200
%define AV_FRAME_W_BITS 204
%define AV_FRAME_H_BITS 208
%define AV_FRAME_SIZE_OVERRIDE 212
%define AV_SHOW_EXISTING 216
%define AV_BASE_Q 220
%define AV_CODED_LOSSLESS 224
%define AV_ALL_LOSSLESS 228
%define AV_ALLOW_INTRABC 232
%define AV_DISABLE_CDF 236
%define AV_PRIMARY_REF 240
%define AV_REFRESH_FLAGS 244
%define AV_ORDER_HINT 248
%define AV_ERROR_RESILIENT 252
%define AV_UNIFORM_TILES 256
%define AV_USE128 260
%define AV_ENABLE_CDEF 264
%define AV_ENABLE_RESTORATION 268
%define AV_ENABLE_SUPERRES 272
%define AV_FILM_GRAIN_PRESENT 276
%define AV_APPLY_GRAIN 280
%define AV_SEG_ENABLED 284
%define AV_DELTA_Q_PRESENT 288
%define AV_TX_MODE 292
%define AV_REFERENCE_SELECT 296
%define AV_SKIP_MODE_PRESENT 300
%define AV_ALLOW_WARPED 304
%define AV_REDUCED_TX_SET 308
%define AV_NUM_PLANES 312
%define AV_SEPARATE_UV 316
%define AV_ORDER_HINT_BITS 320
%define AV_ENABLE_ORDER_HINT 324
%define AV_ENABLE_WARPED_SEQ 328
%define AV_SEQ_FORCE_SCT 332
%define AV_SEQ_FORCE_IMV 336
%define AV_ISPE_W 340
%define AV_ISPE_H 344
%define AV_ALPHA_EXTENTS 348
%define AV_HAS_AV1C 352
%define AV_HAS_ISPE 356
%define AV_COLR_TYPE 360
%define AV_PIXI_DEPTH 364
%define AV_TILE_START 368
%define AV_TILE_END 372
%define AV_TILES_LOCATED 376
%define AV_HEADER_BYTES_FRAME 380
%define AV_TG_OFF 384
%define AV_TG_LEN 392
%define AV_ALPHA_OFF 400
%define AV_ALPHA_LEN 408
%define AV_ALPHA_ISPE_W 416
%define AV_ALPHA_ISPE_H 420
%define AV_FRAME_NON_INTRA 424
%define AV_AV1C_DEPTH 428
%define AV_AV1C_CHROMA 432
%define AV_HANDLER 436
%define AV_ITEM_COUNT 440
%define AV_PROP_COUNT 444
%define AV_TILES_TOTAL 448
%define AV_SHOWABLE 452
%define AV_AV1C_CONFIG_OFF 456
%define AV_AV1C_CONFIG_LEN 464
%define AV_ENABLE_REF_MVS 472
%define AV_FILTER_INTRA_BITS 476
%define AV_DELTA_FID_M2 480
%define AV_ADD_FID_M1 484
%define AV_DECODER_MODEL_PRESENT 488
%define AV_EQUAL_PIC_INTERVAL 492
%define AV_BUF_REMOVAL_LEN_M1 496
%define AV_FRAME_PRES_LEN_M1 500
%define AV_OP_CNT_M1 504
%define AV_BUF_DELAY_LEN_M1 508
%define AV_DELTA_Q 512
%define AV_USING_QMATRIX 532
%define AV_QM_Y 536
%define AV_QM_U 540
%define AV_QM_V 544
%define AV_LF_LEVEL 548
%define AV_LF_SHARPNESS 564
%define AV_LF_DELTA_ENABLED 568
%define AV_CDEF_DAMPING 572
%define AV_CDEF_BITS 576
%define AV_CDEF_STRENGTHS 580
%define AV_LR_TYPE 708
%define AV_LR_UNIT_SHIFT 720
%define AV_LR_UV_SHIFT 724
%define AV_USES_LR 728
%define AV_SEG_UPDATE_MAP 732
%define AV_SEG_TEMPORAL 736
%define AV_SEG_UPDATE_DATA 740
%define AV_SEG_FEATURE_DATA 744
%define AV_SEG_FEATURE_EN 1000
%define AV_TILES 1064
%define AV_MI_COL_STARTS 1576
%define AV_MI_ROW_STARTS 1836
; zone interne
%define AV_BR_BASE 2096
%define AV_BR_END 2104
%define AV_BR_BITPOS 2112
%define AV_BR_ERR 2120
%define AV_OP_IDC 2136
%define AV_OP_DMP 2264
%define AV_PROPS 2296
%define AV_ITEMS 2808
%define AV_DIAG_TYPE 3864
%define AV_DIAG_POS 3872
%define AV_DIAG_SIZE 3880
%define AV_DIAG_END 3888
%define AV_BUDGET 3896
%define AV_DEADLINE 3904
%define AV_LF_REF_DELTAS 3912
%define AV_LF_MODE_DELTAS 3944
%define AV_DELTA_LF_PRESENT 3952
%define AV_DELTA_LF_RES 3956
%define AV_DELTA_LF_MULTI 3960
%define AV_LF_DELTA_UPDATE 3964
%define AV_DELTA_Q_RES 3968
%define AV_ALPHA_AV1C_OFF 3976      ; q configOBUs av1C alpha (v51, 0 si absent)
%define AV_ALPHA_AV1C_LEN 3984      ; q
%define AV_ALPHA_AV1C_DEPTH 3992    ; profondeur av1C alpha
%define AV_ALPHA_AV1C_CHROMA 3996   ; chroma av1C alpha
; v55 film grain (zone 4096+, AV_INFO_SIZE 8192)
%define AV_GRAIN_SEED 4096
%define AV_GRAIN_UPDATE 4100
%define AV_GRAIN_NUM_Y 4104
%define AV_GRAIN_NUM_CB 4108
%define AV_GRAIN_NUM_CR 4112
%define AV_GRAIN_CHROMA_FROM_LUMA 4116
%define AV_GRAIN_SCALING_M8 4120
%define AV_GRAIN_AR_LAG 4124
%define AV_GRAIN_AR_SHIFT_M6 4128
%define AV_GRAIN_SCALE_SHIFT 4132
%define AV_GRAIN_CB_MULT 4136
%define AV_GRAIN_CB_LUMA_MULT 4140
%define AV_GRAIN_CB_OFFSET 4144
%define AV_GRAIN_CR_MULT 4148
%define AV_GRAIN_CR_LUMA_MULT 4152
%define AV_GRAIN_CR_OFFSET 4156
%define AV_GRAIN_OVERLAP 4160
%define AV_GRAIN_CLIP 4164
%define AV_GRAIN_VALID 4168
%define AV_GRAIN_Y_VAL 4180
%define AV_GRAIN_Y_SCALE 4194
%define AV_GRAIN_CB_VAL 4208
%define AV_GRAIN_CB_SCALE 4218
%define AV_GRAIN_CR_VAL 4228
%define AV_GRAIN_CR_SCALE 4238
%define AV_GRAIN_AR_Y 4248
%define AV_GRAIN_AR_CB 4272
%define AV_GRAIN_AR_CR 4297

; Macros bit-reader : r12 = info dans toutes les fonctions de parsing OBU.
%macro AVF 1
    mov rcx,r12
    mov edx,%1
    call AvBrF
%endmacro
%macro AVFS 2
    AVF %2
    mov [r12+%1],eax
%endmacro

; ---------------------------------------------------------------- bit reader
; AvBrInit(rcx=info, rdx=ptr, r8=len)
AvBrInit:
    mov [rcx+AV_BR_BASE],rdx
    lea rax,[rdx+r8]
    mov [rcx+AV_BR_END],rax
    mov qword [rcx+AV_BR_BITPOS],0
    mov dword [rcx+AV_BR_ERR],0
    ret

; AvBrF(rcx=info, edx=n 0..32) -> eax ; depassement : err=1, retour 0,
; position clampee a la fin (aucune lecture hors bornes, jamais).
AvBrF:
    test edx,edx
    jz .zero
    push rbx
    mov rbx,rcx
    mov r8,[rbx+AV_BR_END]
    sub r8,[rbx+AV_BR_BASE]
    shl r8,3                    ; bits totaux
    mov r9,[rbx+AV_BR_BITPOS]
    mov eax,edx
    add rax,r9
    cmp rax,r8
    ja .over
    xor eax,eax                 ; valeur
    mov r10,[rbx+AV_BR_BASE]
.loop:
    mov r11,r9
    shr r11,3
    movzx r11d,byte [r10+r11]
    mov ecx,r9d
    and ecx,7
    neg ecx
    add ecx,7                   ; 7-(bitpos&7)
    shr r11d,cl
    and r11d,1
    shl eax,1
    or eax,r11d
    inc r9
    dec edx
    jnz .loop
    mov [rbx+AV_BR_BITPOS],r9
    pop rbx
    ret
.over:
    mov dword [rbx+AV_BR_ERR],1
    mov [rbx+AV_BR_BITPOS],r8
    xor eax,eax
    pop rbx
    ret
.zero:
    xor eax,eax
    ret

; AvBrSu(rcx=info, edx=n) -> eax signe (complement a deux sur n bits)
AvBrSu:
    push rbp
    mov rbp,rsp
    sub rsp,32
    mov [rbp-8],rdx
    call AvBrF
    mov rcx,[rbp-8]
    dec rcx
    mov edx,1
    shl edx,cl                  ; signMask
    test eax,edx
    jz .done
    sub eax,edx
    sub eax,edx                 ; eax = valeur - 2*signMask
.done:
    leave
    ret

; AvBrNs(rcx=info, edx=n) -> eax dans 0..n-1 (ns(n) AV1)
AvBrNs:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    cmp edx,1
    jbe .zero
    bsr eax,edx                 ; FloorLog2(n)
    inc eax                     ; w
    mov [rbp-24],rax
    mov ecx,eax
    mov eax,1
    shl eax,cl
    sub rax,[rbp-16]            ; m = (1<<w)-n
    mov [rbp-32],rax
    mov rcx,[rbp-8]
    mov rdx,[rbp-24]
    dec edx
    call AvBrF                  ; v = f(w-1)
    cmp rax,[rbp-32]
    jb .done
    mov [rbp-40],rax
    mov rcx,[rbp-8]
    mov edx,1
    call AvBrF                  ; extra_bit
    mov rcx,[rbp-40]
    lea eax,[rcx*2+rax]
    sub rax,[rbp-32]
.done:
    leave
    ret
.zero:
    xor eax,eax
    leave
    ret

; AvBrUvlc(rcx=info) -> eax ; borne : 32 zeros max puis err
AvBrUvlc:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx
    mov qword [rbp-16],0        ; leadingZeros
.loop:
    cmp qword [rbp-16],32
    jae .err
    mov rcx,[rbp-8]
    mov edx,1
    call AvBrF
    mov rcx,[rbp-8]
    cmp dword [rcx+AV_BR_ERR],0
    jne .zero
    test eax,eax
    jnz .found
    inc qword [rbp-16]
    jmp .loop
.found:
    cmp qword [rbp-16],0
    je .zero
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    call AvBrF
    mov rcx,[rbp-16]
    mov edx,1
    shl edx,cl
    lea eax,[rax+rdx-1]
    leave
    ret
.err:
    mov rcx,[rbp-8]
    mov dword [rcx+AV_BR_ERR],1
.zero:
    xor eax,eax
    leave
    ret

; AvBrLeb128(rcx=info) -> rax ; suppose aligne octet, max 8 octets,
; valeur <= 2^32-1, 8e octet sans bit de continuation (spec AV1).
AvBrLeb128:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx
    mov rax,[rcx+AV_BR_BITPOS]
    test rax,7
    jnz .err
    mov qword [rbp-16],0        ; valeur
    mov qword [rbp-24],0        ; i
.loop:
    cmp qword [rbp-24],8
    jae .err
    mov rcx,[rbp-8]
    mov edx,8
    call AvBrF
    mov rcx,[rbp-8]
    cmp dword [rcx+AV_BR_ERR],0
    jne .zero
    mov [rbp-32],rax
    and eax,0x7F
    mov rcx,[rbp-24]
    lea rcx,[rcx*8]
    sub rcx,[rbp-24]            ; i*7
    shl rax,cl
    or [rbp-16],rax
    inc qword [rbp-24]
    test qword [rbp-32],0x80
    jnz .loop
    mov rax,0xFFFFFFFF
    cmp [rbp-16],rax
    ja .err
    mov rax,[rbp-16]
    leave
    ret
.err:
    mov rcx,[rbp-8]
    mov dword [rcx+AV_BR_ERR],1
.zero:
    xor eax,eax
    leave
    ret

; AvBrAlign(rcx=info) -> eax 1 si zero_bits jusqu'a l'octet, sinon err
AvBrAlign:
    push rbp
    mov rbp,rsp
    sub rsp,32
    mov [rbp-8],rcx
.loop:
    mov rax,[rcx+AV_BR_BITPOS]
    test rax,7
    jz .ok
    mov edx,1
    call AvBrF
    mov rcx,[rbp-8]
    cmp dword [rcx+AV_BR_ERR],0
    jne .bad
    test eax,eax
    jnz .badset
    jmp .loop
.ok:
    mov eax,1
    leave
    ret
.badset:
    mov dword [rcx+AV_BR_ERR],1
.bad:
    xor eax,eax
    leave
    ret

; AvBrTrailing(rcx=info) -> eax 1 si trailing_one_bit + zeros jusqu'a la fin
AvBrTrailing:
    push rbp
    mov rbp,rsp
    sub rsp,32
    mov [rbp-8],rcx
    mov rax,[rcx+AV_BR_END]
    sub rax,[rcx+AV_BR_BASE]
    shl rax,3
    cmp [rcx+AV_BR_BITPOS],rax
    jae .badset
    mov edx,1
    call AvBrF
    cmp eax,1
    jne .badset2
.loop:
    mov rcx,[rbp-8]
    mov rax,[rcx+AV_BR_END]
    sub rax,[rcx+AV_BR_BASE]
    shl rax,3
    cmp [rcx+AV_BR_BITPOS],rax
    jae .ok
    mov edx,1
    call AvBrF
    test eax,eax
    jnz .badset2
    jmp .loop
.ok:
    mov eax,1
    leave
    ret
.badset:
    mov rcx,[rbp-8]
.badset2:
    mov rcx,[rbp-8]
    mov dword [rcx+AV_BR_ERR],1
    xor eax,eax
    leave
    ret

; AvReadBE(rcx=ptr, edx=n 0..8) -> rax ; bornes verifiees par l'appelant
AvReadBE:
    xor eax,eax
    test edx,edx
    jz .done
.loop:
    shl rax,8
    movzx r8d,byte [rcx]
    or rax,r8
    inc rcx
    dec edx
    jnz .loop
.done:
    ret

; AvBoxHdr(rcx=buf, rdx=pos, r8=end, r9=out) -> eax 0 ou 3
; out: +0 type dword brut, +8 hdr_len q, +16 box_end q, +24 size q
; Gere size 32 bits, largesize (size==1) et size==0 (jusqu'a end).
; v32 budget dur parse (meme contrat que decoders.inc, code retour 33) :
; AvBudgetCharge(rdx=unites, r12=info) -> eax 1 ok / 0 depasse.
; Preserve tout sauf rax.
AvBudgetCharge:
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[r12+AV_BUDGET]
    mov r8,rax
    sub rax,rdx
    mov [r12+AV_BUDGET],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok
    cmp qword [r12+AV_DEADLINE],0
    je .ok
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[r12+AV_DEADLINE]
    jae .over
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over:
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret

AvBoxHdr:
    push rdx
    mov edx,4096                  ; budget par boite parsee
    call AvBudgetCharge
    pop rdx
    test eax,eax
    jnz .budgetok
    mov eax,33
    ret
.budgetok:
    mov rax,r8
    sub rax,rdx
    cmp rax,8
    jb .err
    mov eax,[rcx+rdx+4]
    mov [r9],eax
    mov eax,[rcx+rdx]
    bswap eax                   ; size32 BE
    test eax,eax
    jz .toend
    cmp eax,1
    je .large
    mov [r9+24],rax
    mov qword [r9+8],8
    jmp .check
.large:
    cmp r8,rdx
    ; besoin de 16 octets
    mov rax,r8
    sub rax,rdx
    cmp rax,16
    jb .err
    mov rax,[rcx+rdx+8]
    bswap rax
    mov [r9+24],rax
    mov qword [r9+8],16
    jmp .check
.toend:
    mov rax,r8
    sub rax,rdx
    mov [r9+24],rax
    mov qword [r9+8],8
.check:
    mov rax,[r9+24]
    cmp rax,[r9+8]
    jb .err
    add rax,rdx
    jc .err
    cmp rax,r8
    ja .err
    mov [r9+16],rax
    xor eax,eax
    ret
.err:
    ; v27 diagnostic : boite fautive (r12=info, convention conteneur)
    mov [r12+AV_DIAG_POS],rdx
    mov [r12+AV_DIAG_END],r8
    mov qword [r12+AV_DIAG_SIZE],0
    mov dword [r12+AV_DIAG_TYPE],0
    mov rax,r8
    sub rax,rdx
    cmp rax,4
    jb .errdone
    mov eax,[rcx+rdx]
    bswap eax
    mov [r12+AV_DIAG_SIZE],rax
    cmp rax,1
    jne .errtype
    mov rax,r8
    sub rax,rdx
    cmp rax,16
    jb .errtype
    mov rax,[rcx+rdx+8]
    bswap rax
    mov [r12+AV_DIAG_SIZE],rax
.errtype:
    mov rax,r8
    sub rax,rdx
    cmp rax,8
    jb .errdone
    mov eax,[rcx+rdx+4]
    mov [r12+AV_DIAG_TYPE],eax
.errdone:
    mov eax,3
    ret

; AvChromaCode(eax=mono, edx=subsx, r8d=subsy) -> eax code chroma
AvChromaCode:
    test eax,eax
    jnz .mono
    test edx,edx
    jz .x0
    test r8d,r8d
    jnz .c420
    mov eax,2
    ret
.x0:
    test r8d,r8d
    jnz .c440
    mov eax,3
    ret
.c420:
    mov eax,1
    ret
.c440:
    mov eax,4
    ret
.mono:
    xor eax,eax
    ret

; AvifIsAvif(rcx=buf, rdx=len) -> eax 1/0 (dispatch, lecture bornee)
AvifIsAvif:
    cmp rdx,16
    jb .no
    cmp dword [rcx+4],'ftyp'
    jne .no
    mov eax,[rcx]
    bswap eax
    mov r10d,8
    cmp eax,1
    jne .size
    cmp rdx,24
    jb .no
    mov rax,[rcx+8]
    bswap rax
    mov r10d,16
.size:
    lea r11,[r10+8]             ; at least major brand + minor version
    cmp rax,r11
    jb .no
    test al,3
    jnz .no
    cmp rax,rdx
    cmova rax,rdx               ; partial prefix is valid for preselection
    lea r9,[r10+256]
    cmp rax,r9
    cmova rax,r9
    cmp dword [rcx+r10],'avif'
    je .yes
    cmp dword [rcx+r10],'avis'
    je .yes
    sub rax,4                   ; last complete compatible brand
.scan:
    cmp r11,rax
    ja .no
    cmp dword [rcx+r11],'avif'
    je .yes
    cmp dword [rcx+r11],'avis'
    je .yes
    add r11,4
    jmp .scan
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; Zone interne supplementaire (dans AV_INFO_SIZE)
%define AV_IDAT_OFF 3832
%define AV_IDAT_LEN 3840
%define AV_IDAT_PRESENT 3848
%define AV_PRIMARY_ASSOC_CNT 3856

; Convention interne conteneur/OBU : r12=info, r13=buf, r14=len fichier.
; Chaque fonction preserve rbx,rbp,r12-r15 et retourne eax=0 ou code erreur.

; AvStoreItem(ecx=item_id, edx=item_type, r8d=overwrite) ; table 64 max
AvStoreItem:
    test ecx,ecx
    jz .done
    lea r9,[r12+AV_ITEMS]
    xor eax,eax
.scan:
    cmp eax,64
    jae .done
    mov r10d,[r9+rax*8]
    ; entree = 16 octets : id a +0 (index*16), type a +4
    lea r11,[rax*2]
    mov r10d,[r9+r11*8]
    cmp r10d,ecx
    je .found
    test r10d,r10d
    jz .empty
    inc eax
    jmp .scan
.found:
    test r8d,r8d
    jz .done
    lea r11,[rax*2]
    mov [r9+r11*8+4],edx
    ret
.empty:
    lea r11,[rax*2]
    mov [r9+r11*8],ecx
    mov [r9+r11*8+4],edx
.done:
    ret

; AvParseIinf(rcx=payload_start, rdx=box_end) -> eax
AvParseIinf:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov rax,rdx
    sub rax,rcx
    cmp rax,6
    jb .err3
    lea rax,[r13+rcx]
    movzx eax,byte [rax]
    test eax,eax
    jnz .v1
    mov rax,[rbp-8]
    lea rax,[rax+6]
    mov [rbp-24],rax           ; pos enfants
    jmp .loop
.v1:
    mov rax,[rbp-16]
    sub rax,[rbp-8]
    cmp rax,8
    jb .err3
    mov rax,[rbp-8]
    lea rax,[rax+8]
    mov [rbp-24],rax
.loop:
    mov rax,[rbp-24]
    cmp rax,[rbp-16]
    jae .done
    mov rax,[rbp-16]
    sub rax,[rbp-24]
    cmp rax,8
    jb .done                    ; v27 padding <8 octets tolere
    mov rcx,r13
    mov rdx,[rbp-24]
    mov r8,[rbp-16]
    lea r9,[rbp-64]             ; box out (32 o)
    call AvBoxHdr
    test eax,eax
    jnz .ret
    cmp dword [rbp-64],'infe'
    jne .next
    inc dword [r12+AV_ITEM_COUNT]
    mov rax,[rbp-24]
    add rax,[rbp-56]            ; payload start = pos+hdr_len (out+8)
    mov [rbp-72],rax
    mov rax,[rbp-48]            ; box_end (out+16)
    sub rax,[rbp-72]
    cmp rax,4
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    movzx eax,byte [rax]        ; version infe
    cmp eax,2
    je .infe2
    cmp eax,3
    jae .infe3
    ; v0/1 : item_ID u16 a +4, pas de type
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,8
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    movzx ecx,word [rax+4]
    xchg cl,ch
    xor edx,edx
    xor r8d,r8d
    call AvStoreItem
    jmp .next
.infe2:
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,12
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    movzx ecx,word [rax+4]
    xchg cl,ch
    mov edx,[rax+8]
    mov r8d,1
    call AvStoreItem
    jmp .next
.infe3:
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,14
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    mov ecx,[rax+4]
    bswap ecx
    mov edx,[rax+10]
    mov r8d,1
    call AvStoreItem
.next:
    mov rax,[rbp-48]
    mov [rbp-24],rax
    jmp .loop
.done:
    xor eax,eax
.ret:
    leave
    ret
.err3:
    mov eax,3
    leave
    ret

; AvParseIref(rcx=payload_start, rdx=box_end) -> eax ; alpha via 'auxl'
AvParseIref:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov rax,rdx
    sub rax,rcx
    cmp rax,4
    jb .err3
    lea rax,[r13+rcx]
    movzx eax,byte [rax]
    mov [rbp-80],rax            ; version
    mov rax,[rbp-8]
    lea rax,[rax+4]
    mov [rbp-24],rax
.loop:
    mov rax,[rbp-24]
    cmp rax,[rbp-16]
    jae .done
    mov rax,[rbp-16]
    sub rax,[rbp-24]
    cmp rax,8
    jb .done                    ; v27 padding <8 octets tolere
    mov rcx,r13
    mov rdx,[rbp-24]
    mov r8,[rbp-16]
    lea r9,[rbp-64]
    call AvBoxHdr
    test eax,eax
    jnz .ret
    mov rax,[rbp-24]
    add rax,[rbp-56]
    mov [rbp-72],rax            ; pos curseur dans la reference
    ; from_item_ID
    cmp qword [rbp-80],0
    jne .from32
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,4
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    movzx eax,word [rax]
    xchg al,ah
    mov [rbp-88],rax
    add qword [rbp-72],2
    jmp .refcnt
.from32:
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,6
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    mov eax,[rax]
    bswap eax
    mov [rbp-88],rax
    add qword [rbp-72],4
.refcnt:
    lea rax,[r13]
    add rax,[rbp-72]
    movzx eax,word [rax]
    xchg al,ah
    mov [rbp-96],rax            ; ref_count
    add qword [rbp-72],2
    mov qword [rbp-104],0
.refloop:
    mov rax,[rbp-104]
    cmp rax,[rbp-96]
    jae .next
    cmp qword [rbp-80],0
    jne .to32
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,2
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    movzx eax,word [rax]
    xchg al,ah
    mov [rbp-112],rax
    add qword [rbp-72],2
    jmp .check
.to32:
    mov rax,[rbp-48]
    sub rax,[rbp-72]
    cmp rax,4
    jb .err3
    lea rax,[r13]
    add rax,[rbp-72]
    mov eax,[rax]
    bswap eax
    mov [rbp-112],rax
    add qword [rbp-72],4
.check:
    cmp dword [rbp-64],'auxl'
    jne .refnext
    mov eax,[r12+AV_PRIMARY_ID]
    cmp [rbp-112],rax
    jne .refnext
    mov rax,[rbp-88]
    mov [r12+AV_ALPHA_ID],eax
.refnext:
    inc qword [rbp-104]
    jmp .refloop
.next:
    mov rax,[rbp-48]
    mov [rbp-24],rax
    jmp .loop
.done:
    xor eax,eax
.ret:
    leave
    ret
.err3:
    mov eax,3
    leave
    ret

; Macro lecture BE bornee dans iloc : pos=[rbp-24], pe=[rbp-16],
; %1 = offset local destination, %2 = offset local taille (octets)
%macro AVBE 2
    mov rax,[rbp-24]
    add rax,[rbp-%2]
    cmp rax,[rbp-16]
    ja .err6
    lea rcx,[r13]
    add rcx,[rbp-24]
    mov rdx,[rbp-%2]
    call AvReadBE
    mov [rbp-%1],rax
    mov rax,[rbp-%2]
    add [rbp-24],rax
%endmacro

; AvParseIloc(rcx=payload_start, rdx=box_end) -> eax
; Versions 0/1/2, tailles offset/length/base/index 0..8, construction
; 0 (fichier) et 1 (idat) ; 2 et inconnus : refus 14. Extents multiples
; acceptes si contigus (extraction byte-exacte par pointeur+longueur),
; sinon refus 7. data_reference_index != 0 : refus 7.
AvParseIloc:
    push rbp
    mov rbp,rsp
    sub rsp,320
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],rcx            ; pos
    mov rax,rdx
    sub rax,rcx
    cmp rax,6
    jb .err6
    lea rax,[r13+rcx]
    movzx eax,byte [rax]
    mov [rbp-32],rax            ; version
    cmp eax,2
    ja .err6
    lea rax,[r13]
    add rax,[rbp-8]
    movzx eax,byte [rax+4]
    mov ecx,eax
    shr ecx,4
    mov [rbp-40],rcx            ; offset_size
    and eax,15
    mov [rbp-48],rax            ; length_size
    lea rax,[r13]
    add rax,[rbp-8]
    movzx eax,byte [rax+5]
    mov ecx,eax
    shr ecx,4
    mov [rbp-56],rcx            ; base_offset_size
    and eax,15
    mov [rbp-64],rax            ; index_size
    cmp qword [rbp-40],8
    ja .err6
    cmp qword [rbp-48],8
    ja .err6
    cmp qword [rbp-56],8
    ja .err6
    cmp qword [rbp-64],8
    ja .err6
    add qword [rbp-24],6
    cmp qword [rbp-32],2
    jae .cnt32
    mov qword [rbp-72],2
    AVBE 80,72                  ; item_count u16
    jmp .cntok
.cnt32:
    mov qword [rbp-72],4
    AVBE 80,72
.cntok:
    cmp qword [rbp-80],4096
    ja .err6
    mov qword [rbp-88],0        ; i item
.itemloop:
    mov rax,[rbp-88]
    cmp rax,[rbp-80]
    jae .done
    cmp qword [rbp-32],2
    jae .id32
    mov qword [rbp-72],2
    AVBE 96,72                  ; item_ID
    jmp .idok
.id32:
    mov qword [rbp-72],4
    AVBE 96,72
.idok:
    mov qword [rbp-104],0       ; construction
    cmp qword [rbp-32],1
    jb .noconst
    mov qword [rbp-72],2
    AVBE 104,72
    and qword [rbp-104],0xF
.noconst:
    mov qword [rbp-72],2
    AVBE 112,72                 ; data_reference_index
    AVBE 120,56                 ; base_offset
    mov qword [rbp-72],2
    AVBE 128,72                 ; extent_count
    cmp qword [rbp-128],1024
    ja .err6
    ; cible ?
    mov qword [rbp-136],0       ; 1 primaire, 2 alpha
    mov eax,[r12+AV_PRIMARY_ID]
    cmp [rbp-96],rax
    jne .chkalpha
    mov qword [rbp-136],1
    jmp .targetok
.chkalpha:
    mov eax,[r12+AV_ALPHA_ID]
    test eax,eax
    jz .targetok
    cmp [rbp-96],rax
    jne .targetok
    mov qword [rbp-136],2
.targetok:
    cmp qword [rbp-136],0
    je .extloop
    cmp qword [rbp-112],0
    jne .err7
    cmp qword [rbp-104],1
    ja .err14
    cmp qword [rbp-104],1
    jne .constok
    cmp dword [r12+AV_IDAT_PRESENT],0
    je .err6
.constok:
    cmp qword [rbp-128],0
    je .err6
.extloop:
    mov qword [rbp-144],0       ; j extent
    mov qword [rbp-152],0       ; first_off resolu
    mov qword [rbp-160],0       ; total
    mov qword [rbp-168],0       ; prev_end
.extone:
    mov rax,[rbp-144]
    cmp rax,[rbp-128]
    jae .extdone
    cmp qword [rbp-32],1
    jb .noindex
    cmp qword [rbp-64],0
    je .noindex
    AVBE 176,64                 ; extent_index (ignore)
.noindex:
    AVBE 184,40                 ; extent_offset
    AVBE 192,48                 ; extent_length
    cmp qword [rbp-136],0
    je .extnext
    ; resolution : off = base + extent_offset, bornes selon construction
    mov rax,[rbp-120]
    add rax,[rbp-184]
    jc .err6
    mov [rbp-200],rax           ; off relatif (fichier ou idat)
    cmp qword [rbp-104],1
    je .idatlim
    mov rax,r14                 ; limite = taille fichier
    jmp .limok
.idatlim:
    mov rax,[r12+AV_IDAT_LEN]
.limok:
    mov [rbp-208],rax
    cmp [rbp-200],rax
    ja .err6
    cmp qword [rbp-192],0
    jne .lenok
    mov rax,[rbp-208]
    sub rax,[rbp-200]
    mov [rbp-192],rax           ; longueur 0 = jusqu'a la fin
.lenok:
    mov rax,[rbp-200]
    add rax,[rbp-192]
    jc .err6
    cmp rax,[rbp-208]
    ja .err6
    mov rax,[rbp-200]
    cmp qword [rbp-104],1
    jne .absok
    add rax,[r12+AV_IDAT_OFF]
.absok:
    mov [rbp-216],rax           ; off absolu fichier
    cmp qword [rbp-144],0
    jne .contig
    mov [rbp-152],rax
    jmp .accum
.contig:
    cmp rax,[rbp-168]
    jne .err7                   ; non contigu : refus propre documente
.accum:
    mov rax,[rbp-192]
    add [rbp-160],rax
    mov rax,[rbp-216]
    add rax,[rbp-192]
    mov [rbp-168],rax
.extnext:
    inc qword [rbp-144]
    jmp .extone
.extdone:
    cmp qword [rbp-136],1
    je .storeprim
    cmp qword [rbp-136],2
    je .storealpha
    jmp .itemnext
.storeprim:
    mov rax,[rbp-152]
    mov [r12+AV_ITEM_OFF],rax
    mov rax,[rbp-160]
    mov [r12+AV_ITEM_LEN],rax
    mov rax,[rbp-128]
    mov [r12+AV_EXTENT_COUNT],eax
    mov rax,[rbp-104]
    mov [r12+AV_CONSTRUCTION],eax
    jmp .itemnext
.storealpha:
    mov rax,[rbp-152]
    mov [r12+AV_ALPHA_OFF],rax
    mov rax,[rbp-160]
    mov [r12+AV_ALPHA_LEN],rax
    mov rax,[rbp-128]
    mov [r12+AV_ALPHA_EXTENTS],eax
.itemnext:
    inc qword [rbp-88]
    jmp .itemloop
.done:
    cmp qword [r12+AV_ITEM_LEN],0
    je .err6
    xor eax,eax
    leave
    ret
.err6:
    mov eax,6
    leave
    ret
.err7:
    mov eax,7
    leave
    ret
.err14:
    mov eax,14
    leave
    ret

; AvParseAv1c(rcx=payload_off, rdx=payload_len) -> eax 0/8
AvParseAv1c:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    cmp rdx,4
    jb .err8
    lea rax,[r13+rcx]
    movzx eax,byte [rax]
    mov ecx,eax
    and ecx,0x80
    jz .err8
    and eax,0x7F
    cmp eax,1
    jne .err8
    mov dword [r12+AV_HAS_AV1C],1
    lea rax,[r13]
    add rax,[rbp-8]
    movzx eax,byte [rax+1]
    mov ecx,eax
    shr ecx,5
    mov [r12+AV_PROFILE],ecx
    and eax,0x1F
    mov [r12+AV_LEVEL],eax
    lea rax,[r13]
    add rax,[rbp-8]
    movzx eax,byte [rax+2]
    mov [rbp-24],rax
    shr eax,7
    mov [r12+AV_TIER],eax
    mov rax,[rbp-24]
    shr rax,6
    and eax,1
    mov [rbp-32],rax            ; high_bitdepth
    mov rax,[rbp-24]
    shr rax,5
    and eax,1
    mov [rbp-40],rax            ; twelve_bit
    ; profondeur
    cmp dword [r12+AV_PROFILE],2
    jne .depth_std
    cmp qword [rbp-32],0
    je .depth_std
    cmp qword [rbp-40],0
    je .depth10
    mov dword [r12+AV_AV1C_DEPTH],12
    jmp .chroma
.depth10:
    mov dword [r12+AV_AV1C_DEPTH],10
    jmp .chroma
.depth_std:
    cmp qword [rbp-32],0
    je .depth8
    mov dword [r12+AV_AV1C_DEPTH],10
    jmp .chroma
.depth8:
    mov dword [r12+AV_AV1C_DEPTH],8
.chroma:
    mov rax,[rbp-24]
    shr rax,4
    and eax,1                   ; mono
    mov rcx,[rbp-24]
    shr rcx,3
    and ecx,1
    mov edx,ecx                 ; subsx
    mov rcx,[rbp-24]
    shr rcx,2
    and ecx,1
    mov r8d,ecx                 ; subsy
    call AvChromaCode
    mov [r12+AV_AV1C_CHROMA],eax
    mov rax,[rbp-24]
    and eax,3
    mov [r12+AV_CSP],eax
    mov rax,[rbp-8]
    lea rax,[rax+4]
    mov [r12+AV_AV1C_CONFIG_OFF],rax
    mov rax,[rbp-16]
    sub rax,4
    mov [r12+AV_AV1C_CONFIG_LEN],rax
    xor eax,eax
    leave
    ret
.err8:
    mov eax,8
    leave
    ret

; AvApplyProp(rcx=index0 propriete, rdx=is_alpha) -> eax 0/8
AvApplyProp:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    lea rax,[r12+AV_PROPS]
    lea rcx,[rcx*2]
    lea rax,[rax+rcx*8]         ; entree 16 o : type,len,off q
    mov ecx,[rax]
    mov [rbp-24],rcx            ; type
    mov ecx,[rax+4]
    mov [rbp-32],rcx            ; len payload
    mov rax,[rax+8]
    mov [rbp-40],rax            ; off payload
    cmp dword [rbp-24],'ispe'
    je .ispe
    cmp dword [rbp-24],'av1C'
    je .av1c
    cmp dword [rbp-24],'colr'
    je .colr
    cmp dword [rbp-24],'pixi'
    je .pixi
    xor eax,eax
    leave
    ret
.ispe:
    cmp qword [rbp-32],12
    jb .err8
    lea rax,[r13]
    add rax,[rbp-40]
    mov ecx,[rax+4]
    bswap ecx
    mov [rbp-48],rcx            ; w
    mov ecx,[rax+8]
    bswap ecx
    mov [rbp-56],rcx            ; h
    cmp qword [rbp-16],0
    jne .ispe_alpha
    cmp dword [r12+AV_HAS_ISPE],0
    jne .ok
    mov rax,[rbp-48]
    mov [r12+AV_ISPE_W],eax
    mov rax,[rbp-56]
    mov [r12+AV_ISPE_H],eax
    mov dword [r12+AV_HAS_ISPE],1
    jmp .ok
.ispe_alpha:
    cmp dword [r12+AV_ALPHA_ISPE_W],0
    jne .ok
    mov rax,[rbp-48]
    mov [r12+AV_ALPHA_ISPE_W],eax
    mov rax,[rbp-56]
    mov [r12+AV_ALPHA_ISPE_H],eax
    jmp .ok
.av1c:
    cmp qword [rbp-16],0
    je .av1c_prim
    ; v51 alpha : stocker ses configOBUs (seq de repli si l'item
    ; alpha n'en contient pas), sans ecraser les champs primaires.
    cmp qword [r12+AV_ALPHA_AV1C_LEN],0
    jne .ok
    cmp qword [rbp-32],4
    jb .err8
    lea rax,[r13]
    add rax,[rbp-40]
    movzx eax,byte [rax]
    test eax,0x80
    jz .err8
    and eax,0x7F
    cmp eax,1
    jne .err8
    mov rax,[rbp-40]
    lea rax,[rax+4]
    mov [r12+AV_ALPHA_AV1C_OFF],rax
    mov rax,[rbp-32]
    sub rax,4
    mov [r12+AV_ALPHA_AV1C_LEN],rax
    jmp .ok
.av1c_prim:
    cmp dword [r12+AV_HAS_AV1C],0
    jne .ok
    mov rcx,[rbp-40]
    mov rdx,[rbp-32]
    call AvParseAv1c
    leave
    ret
.colr:
    cmp qword [rbp-16],0
    jne .ok
    cmp dword [r12+AV_COLR_TYPE],0
    jne .ok
    cmp qword [rbp-32],4
    jb .ok
    lea rax,[r13]
    add rax,[rbp-40]
    mov eax,[rax]
    bswap eax
    mov [r12+AV_COLR_TYPE],eax
    jmp .ok
.pixi:
    cmp qword [rbp-16],0
    jne .ok
    cmp dword [r12+AV_PIXI_DEPTH],0
    jne .ok
    cmp qword [rbp-32],6
    jb .ok
    lea rax,[r13]
    add rax,[rbp-40]
    movzx eax,byte [rax+5]
    mov [r12+AV_PIXI_DEPTH],eax
.ok:
    xor eax,eax
    leave
    ret
.err8:
    mov eax,8
    leave
    ret

; AvParseIprp(rcx=payload_start, rdx=box_end) -> eax
; ipco : table proprietes (32 max, indexees a partir de 1) ;
; ipma : associations primaire/alpha appliquees au fil de l'eau ;
; repli sans association primaire : toutes les proprietes.
AvParseIprp:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov qword [rbp-24],0        ; ipco ps (0 = absent, ps>0 toujours)
    mov qword [rbp-32],0        ; ipco pe
    mov qword [rbp-40],0        ; ipma ps
    mov qword [rbp-48],0        ; ipma pe
    mov rax,rcx
    mov [rbp-56],rax            ; pos
.childloop:
    mov rax,[rbp-56]
    cmp rax,[rbp-16]
    jae .children_done
    mov rax,[rbp-16]
    sub rax,[rbp-56]
    cmp rax,8
    jb .children_done           ; v27 padding <8 octets tolere
    mov rcx,r13
    mov rdx,[rbp-56]
    mov r8,[rbp-16]
    lea r9,[rbp-96]             ; box out
    call AvBoxHdr
    test eax,eax
    jnz .ret
    mov rax,[rbp-56]
    add rax,[rbp-88]            ; payload start
    cmp dword [rbp-96],'ipco'
    je .setipco
    cmp dword [rbp-96],'ipma'
    je .setipma
    jmp .childnext
.setipco:
    mov [rbp-24],rax
    mov rax,[rbp-80]
    mov [rbp-32],rax
    jmp .childnext
.setipma:
    mov [rbp-40],rax
    mov rax,[rbp-80]
    mov [rbp-48],rax
.childnext:
    mov rax,[rbp-80]
    mov [rbp-56],rax
    jmp .childloop
.children_done:
    cmp qword [rbp-24],0
    je .ipma_phase
    mov rax,[rbp-24]
    mov [rbp-56],rax
.prop_loop:
    mov rax,[rbp-56]
    cmp rax,[rbp-32]
    jae .ipma_phase
    mov rax,[rbp-32]
    sub rax,[rbp-56]
    cmp rax,8
    jb .ipma_phase              ; v27 padding <8 octets tolere
    mov rcx,r13
    mov rdx,[rbp-56]
    mov r8,[rbp-32]
    lea r9,[rbp-96]
    call AvBoxHdr
    test eax,eax
    jnz .ret
    cmp dword [r12+AV_PROP_COUNT],32
    jae .prop_next
    mov eax,[r12+AV_PROP_COUNT]
    lea rcx,[r12+AV_PROPS]
    lea rdx,[rax*2]
    lea rcx,[rcx+rdx*8]
    mov eax,[rbp-96]
    mov [rcx],eax               ; type
    mov rax,[rbp-80]
    sub rax,[rbp-56]
    sub rax,[rbp-88]
    mov [rcx+4],eax             ; len payload
    mov rax,[rbp-56]
    add rax,[rbp-88]
    mov [rcx+8],rax             ; off payload
    inc dword [r12+AV_PROP_COUNT]
.prop_next:
    mov rax,[rbp-80]
    mov [rbp-56],rax
    jmp .prop_loop
.ipma_phase:
    cmp qword [rbp-40],0
    je .fallback
    mov rax,[rbp-48]
    sub rax,[rbp-40]
    cmp rax,8
    jb .err3
    lea rax,[r13]
    add rax,[rbp-40]
    movzx ecx,byte [rax]
    mov [rbp-104],rcx           ; version
    mov ecx,[rax]
    bswap ecx
    and ecx,0xFFFFFF
    mov [rbp-112],rcx           ; flags
    mov ecx,[rax+4]
    bswap ecx
    mov [rbp-120],rcx           ; entry_count
    cmp rcx,4096
    ja .err3
    mov rax,[rbp-40]
    lea rax,[rax+8]
    mov [rbp-56],rax            ; pos
    mov qword [rbp-128],0       ; i entree
.entryloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-120]
    jae .fallback
    cmp qword [rbp-104],1
    jae .eid32
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    cmp rax,3
    jb .err3
    lea rax,[r13]
    add rax,[rbp-56]
    movzx eax,word [rax]
    xchg al,ah
    mov [rbp-136],rax
    add qword [rbp-56],2
    jmp .acnt
.eid32:
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    cmp rax,5
    jb .err3
    lea rax,[r13]
    add rax,[rbp-56]
    mov eax,[rax]
    bswap eax
    mov [rbp-136],rax
    add qword [rbp-56],4
.acnt:
    lea rax,[r13]
    add rax,[rbp-56]
    movzx eax,byte [rax]
    mov [rbp-144],rax           ; association_count
    inc qword [rbp-56]
    ; cible ?
    mov qword [rbp-152],-1      ; -1 aucune, 0 primaire, 1 alpha
    mov eax,[r12+AV_PRIMARY_ID]
    cmp [rbp-136],rax
    jne .chkalpha
    mov qword [rbp-152],0
    mov rax,[rbp-144]
    mov [r12+AV_PRIMARY_ASSOC_CNT],eax
    jmp .assocloop_init
.chkalpha:
    mov eax,[r12+AV_ALPHA_ID]
    test eax,eax
    jz .assocloop_init
    cmp [rbp-136],rax
    jne .assocloop_init
    mov qword [rbp-152],1
.assocloop_init:
    mov qword [rbp-160],0
.assocloop:
    mov rax,[rbp-160]
    cmp rax,[rbp-144]
    jae .entrynext
    test qword [rbp-112],1
    jnz .assoc16
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    cmp rax,1
    jb .err3
    lea rax,[r13]
    add rax,[rbp-56]
    movzx eax,byte [rax]
    and eax,0x7F
    mov [rbp-168],rax
    inc qword [rbp-56]
    jmp .assoc_apply
.assoc16:
    mov rax,[rbp-48]
    sub rax,[rbp-56]
    cmp rax,2
    jb .err3
    lea rax,[r13]
    add rax,[rbp-56]
    movzx eax,word [rax]
    xchg al,ah
    and eax,0x7FFF
    mov [rbp-168],rax
    add qword [rbp-56],2
.assoc_apply:
    cmp qword [rbp-152],0
    jl .assocnext
    cmp qword [rbp-168],1
    jb .assocnext
    mov eax,[r12+AV_PROP_COUNT]
    cmp [rbp-168],rax
    ja .assocnext
    mov rcx,[rbp-168]
    dec rcx
    mov rdx,[rbp-152]
    call AvApplyProp
    test eax,eax
    jnz .ret
.assocnext:
    inc qword [rbp-160]
    jmp .assocloop
.entrynext:
    inc qword [rbp-128]
    jmp .entryloop
.fallback:
    cmp dword [r12+AV_PRIMARY_ASSOC_CNT],0
    jne .done
    mov qword [rbp-160],0
.fbloop:
    mov rax,[rbp-160]
    mov ecx,[r12+AV_PROP_COUNT]
    cmp rax,rcx
    jae .done
    mov rcx,rax
    xor edx,edx
    call AvApplyProp
    test eax,eax
    jnz .ret
    inc qword [rbp-160]
    jmp .fbloop
.done:
    xor eax,eax
.ret:
    leave
    ret
.err3:
    mov eax,3
    leave
    ret

; AvParseSeq(rcx=payload ptr, rdx=len) -> eax 0/10
AvParseSeq:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov r8,rdx
    mov rdx,rcx
    mov rcx,r12
    call AvBrInit
    AVFS AV_PROFILE,3
    cmp eax,2
    ja .err10
    AVFS AV_STILL,1
    AVFS AV_REDUCED,1
    mov dword [r12+AV_DECODER_MODEL_PRESENT],0
    mov dword [r12+AV_EQUAL_PIC_INTERVAL],0
    mov dword [r12+AV_BUF_REMOVAL_LEN_M1],0
    mov dword [r12+AV_FRAME_PRES_LEN_M1],0
    mov dword [r12+AV_OP_CNT_M1],0
    mov qword [rbp-8],0         ; level local
    mov qword [rbp-16],0        ; tier local
    cmp dword [r12+AV_REDUCED],0
    je .notreduced
    AVF 5
    mov [rbp-8],rax
    jmp .dims
.notreduced:
    AVF 1                       ; timing_info_present
    test eax,eax
    jz .idd
    AVF 32
    AVF 32
    AVFS AV_EQUAL_PIC_INTERVAL,1
    cmp eax,0
    je .dmp
    mov rcx,r12
    call AvBrUvlc
.dmp:
    AVFS AV_DECODER_MODEL_PRESENT,1
    cmp eax,0
    je .idd
    AVFS AV_BUF_DELAY_LEN_M1,5
    AVF 32
    AVFS AV_BUF_REMOVAL_LEN_M1,5
    AVFS AV_FRAME_PRES_LEN_M1,5
.idd:
    AVF 1
    mov [rbp-24],rax            ; initial_display_delay_present
    AVFS AV_OP_CNT_M1,5
    mov qword [rbp-32],0        ; i operating point
.oploop:
    mov rax,[rbp-32]
    mov ecx,[r12+AV_OP_CNT_M1]
    cmp rax,rcx
    ja .dims
    AVF 12
    mov rcx,[rbp-32]
    lea rdx,[r12+AV_OP_IDC]
    mov [rdx+rcx*4],eax
    AVF 5
    mov [rbp-40],rax            ; seq_level_idx[i]
    cmp eax,7
    jbe .tier0
    AVF 1
    mov [rbp-48],rax
    jmp .tierok
.tier0:
    mov qword [rbp-48],0
.tierok:
    cmp qword [rbp-32],0
    jne .opdmp
    mov rax,[rbp-40]
    mov [rbp-8],rax
    mov rax,[rbp-48]
    mov [rbp-16],rax
.opdmp:
    cmp dword [r12+AV_DECODER_MODEL_PRESENT],0
    je .opidd
    AVF 1
    mov rcx,[rbp-32]
    lea rdx,[r12+AV_OP_DMP]
    mov [rdx+rcx],al
    test eax,eax
    jz .opidd
    mov edx,[r12+AV_BUF_DELAY_LEN_M1]
    inc edx
    mov rcx,r12
    call AvBrF
    mov edx,[r12+AV_BUF_DELAY_LEN_M1]
    inc edx
    mov rcx,r12
    call AvBrF
    AVF 1
.opidd:
    cmp qword [rbp-24],0
    je .opnext
    AVF 1
    test eax,eax
    jz .opnext
    AVF 4
.opnext:
    inc qword [rbp-32]
    jmp .oploop
.dims:
    AVF 4
    inc eax
    mov [r12+AV_FRAME_W_BITS],eax
    AVF 4
    inc eax
    mov [r12+AV_FRAME_H_BITS],eax
    mov edx,[r12+AV_FRAME_W_BITS]
    mov rcx,r12
    call AvBrF
    inc eax
    mov [r12+AV_MAX_FRAME_W],eax
    mov edx,[r12+AV_FRAME_H_BITS]
    mov rcx,r12
    call AvBrF
    inc eax
    mov [r12+AV_MAX_FRAME_H],eax
    cmp dword [r12+AV_REDUCED],0
    je .fid
    mov dword [r12+AV_FRAME_ID_PRESENT],0
    jmp .fidok
.fid:
    AVFS AV_FRAME_ID_PRESENT,1
.fidok:
    mov dword [r12+AV_DELTA_FID_M2],0
    mov dword [r12+AV_ADD_FID_M1],0
    cmp dword [r12+AV_FRAME_ID_PRESENT],0
    je .sb
    AVFS AV_DELTA_FID_M2,4
    AVFS AV_ADD_FID_M1,3
.sb:
    AVFS AV_USE128,1
    AVF 1
    mov [rbp-56],rax            ; enable_filter_intra
    AVF 1
    shl eax,1
    or rax,[rbp-56]
    mov [r12+AV_FILTER_INTRA_BITS],eax
    cmp dword [r12+AV_REDUCED],0
    je .tools
    mov dword [r12+AV_ENABLE_WARPED_SEQ],0
    mov dword [r12+AV_ENABLE_ORDER_HINT],0
    mov dword [r12+AV_ENABLE_REF_MVS],0
    mov dword [r12+AV_SEQ_FORCE_SCT],2
    mov dword [r12+AV_SEQ_FORCE_IMV],2
    mov dword [r12+AV_ORDER_HINT_BITS],0
    jmp .superres
.tools:
    AVF 1                       ; interintra compound
    AVF 1                       ; masked compound
    AVFS AV_ENABLE_WARPED_SEQ,1
    AVF 1                       ; dual filter
    AVFS AV_ENABLE_ORDER_HINT,1
    cmp eax,0
    je .nohint
    AVF 1                       ; jnt comp
    AVFS AV_ENABLE_REF_MVS,1
    jmp .choose_sct
.nohint:
    mov dword [r12+AV_ENABLE_REF_MVS],0
.choose_sct:
    AVF 1
    test eax,eax
    jz .force_sct
    mov dword [r12+AV_SEQ_FORCE_SCT],2
    jmp .choose_imv
.force_sct:
    AVFS AV_SEQ_FORCE_SCT,1
.choose_imv:
    cmp dword [r12+AV_SEQ_FORCE_SCT],0
    je .imv_select
    AVF 1
    test eax,eax
    jz .force_imv
.imv_select:
    mov dword [r12+AV_SEQ_FORCE_IMV],2
    jmp .hintbits
.force_imv:
    AVFS AV_SEQ_FORCE_IMV,1
.hintbits:
    cmp dword [r12+AV_ENABLE_ORDER_HINT],0
    je .hint0
    AVF 3
    inc eax
    mov [r12+AV_ORDER_HINT_BITS],eax
    jmp .superres
.hint0:
    mov dword [r12+AV_ORDER_HINT_BITS],0
.superres:
    AVFS AV_ENABLE_SUPERRES,1
    AVFS AV_ENABLE_CDEF,1
    AVFS AV_ENABLE_RESTORATION,1
    ; color_config
    AVF 1
    mov [rbp-64],rax            ; high_bitdepth
    cmp dword [r12+AV_PROFILE],2
    jne .depth_std
    cmp qword [rbp-64],0
    je .depth_std
    AVF 1                       ; twelve_bit
    test eax,eax
    jz .depth10
    mov dword [r12+AV_DEPTH],12
    jmp .mono
.depth10:
    mov dword [r12+AV_DEPTH],10
    jmp .mono
.depth_std:
    cmp qword [rbp-64],0
    je .depth8
    mov dword [r12+AV_DEPTH],10
    jmp .mono
.depth8:
    mov dword [r12+AV_DEPTH],8
.mono:
    cmp dword [r12+AV_PROFILE],1
    je .mono0
    AVFS AV_MONO,1
    jmp .planes
.mono0:
    mov dword [r12+AV_MONO],0
.planes:
    cmp dword [r12+AV_MONO],0
    je .planes3
    mov dword [r12+AV_NUM_PLANES],1
    jmp .coldesc
.planes3:
    mov dword [r12+AV_NUM_PLANES],3
.coldesc:
    AVF 1
    test eax,eax
    jz .colunspec
    AVFS AV_CP,8
    AVFS AV_TC,8
    AVFS AV_MC,8
    jmp .colrange
.colunspec:
    mov dword [r12+AV_CP],2
    mov dword [r12+AV_TC],2
    mov dword [r12+AV_MC],2
.colrange:
    mov dword [r12+AV_CSP],0
    mov dword [r12+AV_SEPARATE_UV],0
    cmp dword [r12+AV_MONO],0
    je .notmono
    AVFS AV_FULL_RANGE,1
    mov dword [r12+AV_SUBSX],1
    mov dword [r12+AV_SUBSY],1
    jmp .grain
.notmono:
    cmp dword [r12+AV_CP],1
    jne .range
    cmp dword [r12+AV_TC],13
    jne .range
    cmp dword [r12+AV_MC],0
    jne .range
    mov dword [r12+AV_FULL_RANGE],1
    mov dword [r12+AV_SUBSX],0
    mov dword [r12+AV_SUBSY],0
    AVFS AV_SEPARATE_UV,1
    jmp .grain
.range:
    AVFS AV_FULL_RANGE,1
    cmp dword [r12+AV_PROFILE],0
    je .sub11
    cmp dword [r12+AV_PROFILE],1
    je .sub00
    cmp dword [r12+AV_DEPTH],12
    jne .sub10
    AVFS AV_SUBSX,1
    cmp eax,0
    je .subsy0
    AVFS AV_SUBSY,1
    jmp .csp
.subsy0:
    mov dword [r12+AV_SUBSY],0
    jmp .csp
.sub11:
    mov dword [r12+AV_SUBSX],1
    mov dword [r12+AV_SUBSY],1
    jmp .csp
.sub00:
    mov dword [r12+AV_SUBSX],0
    mov dword [r12+AV_SUBSY],0
    jmp .csp
.sub10:
    mov dword [r12+AV_SUBSX],1
    mov dword [r12+AV_SUBSY],0
.csp:
    cmp dword [r12+AV_SUBSX],0
    je .sepuv
    cmp dword [r12+AV_SUBSY],0
    je .sepuv
    AVFS AV_CSP,2
.sepuv:
    AVFS AV_SEPARATE_UV,1
.grain:
    AVFS AV_FILM_GRAIN_PRESENT,1
    cmp dword [r12+AV_BR_ERR],0
    jne .err10
    mov rcx,r12
    call AvBrTrailing
    test eax,eax
    jz .err10
    mov eax,[r12+AV_MONO]
    mov edx,[r12+AV_SUBSX]
    mov r8d,[r12+AV_SUBSY]
    call AvChromaCode
    mov [r12+AV_CHROMA],eax
    cmp dword [r12+AV_HAS_AV1C],0
    jne .done
    mov rax,[rbp-8]
    mov [r12+AV_LEVEL],eax
    mov rax,[rbp-16]
    mov [r12+AV_TIER],eax
.done:
    xor eax,eax
    leave
    ret
.err10:
    mov eax,10
    leave
    ret

; AvTileLog2(ecx=blkSize, edx=target) -> eax plus petit k : blk<<k >= target
AvTileLog2:
    xor eax,eax
    mov r10d,ecx                ; blkSize preserve (ecx sert au shift)
.loop:
    mov r8d,r10d
    mov ecx,eax
    shl r8d,cl
    cmp r8d,edx
    jae .done
    inc eax
    cmp eax,32
    jb .loop
.done:
    ret

; AvTileInfo() -> eax 0/11 ; br deja initialise, frame_w/h connus
AvTileInfo:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov eax,[r12+AV_FRAME_W]
    add eax,7
    shr eax,3
    lea eax,[rax*2]
    mov [rbp-8],rax             ; MiCols
    mov eax,[r12+AV_FRAME_H]
    add eax,7
    shr eax,3
    lea eax,[rax*2]
    mov [rbp-16],rax            ; MiRows
    cmp dword [r12+AV_USE128],0
    je .sb64
    mov rax,[rbp-8]
    add rax,31
    shr rax,5
    mov [rbp-24],rax            ; sbCols
    mov rax,[rbp-16]
    add rax,31
    shr rax,5
    mov [rbp-32],rax            ; sbRows
    mov qword [rbp-40],5        ; sbShift
    jmp .limits
.sb64:
    mov rax,[rbp-8]
    add rax,15
    shr rax,4
    mov [rbp-24],rax
    mov rax,[rbp-16]
    add rax,15
    shr rax,4
    mov [rbp-32],rax
    mov qword [rbp-40],4
.limits:
    mov rax,[rbp-40]
    lea rax,[rax+2]             ; sbSize (log2)
    mov [rbp-48],rax
    mov ecx,eax
    mov eax,4096
    shr eax,cl
    mov [rbp-56],rax            ; maxTileWidthSb
    mov rcx,[rbp-48]
    lea rcx,[rcx*2]
    mov eax,4096*2304
    shr eax,cl
    mov [rbp-64],rax            ; maxTileAreaSb
    mov ecx,[rbp-56]
    mov edx,[rbp-24]
    call AvTileLog2
    mov [rbp-72],rax            ; minLog2TileCols
    mov rax,[rbp-24]
    cmp rax,64
    jbe .mc1
    mov eax,64
.mc1:
    mov edx,eax
    mov ecx,1
    call AvTileLog2
    mov [rbp-80],rax            ; maxLog2TileCols
    mov rax,[rbp-32]
    cmp rax,64
    jbe .mr1
    mov eax,64
.mr1:
    mov edx,eax
    mov ecx,1
    call AvTileLog2
    mov [rbp-88],rax            ; maxLog2TileRows
    mov rax,[rbp-24]
    imul rax,[rbp-32]
    mov edx,eax
    mov ecx,[rbp-64]
    call AvTileLog2
    cmp rax,[rbp-72]
    jae .mlt
    mov rax,[rbp-72]
.mlt:
    mov [rbp-96],rax            ; minLog2Tiles
    AVFS AV_UNIFORM_TILES,1
    cmp eax,0
    je .nonuniform
    ; --- uniforme : colonnes
    mov rax,[rbp-72]
    mov [r12+AV_TILE_COLS_LOG2],eax
.ucolloop:
    mov eax,[r12+AV_TILE_COLS_LOG2]
    cmp rax,[rbp-80]
    jae .ucoldone
    AVF 1
    test eax,eax
    jz .ucoldone
    inc dword [r12+AV_TILE_COLS_LOG2]
    jmp .ucolloop
.ucoldone:
    mov ecx,[r12+AV_TILE_COLS_LOG2]
    mov eax,1
    shl eax,cl
    mov rcx,rax
    mov rax,[rbp-24]
    lea rax,[rax+rcx-1]
    mov ecx,[r12+AV_TILE_COLS_LOG2]
    shr rax,cl
    mov [rbp-104],rax           ; tileWidthSb
    mov qword [rbp-112],0       ; i
    mov qword [rbp-120],0       ; startSb
.ucolstarts:
    mov rax,[rbp-120]
    cmp rax,[rbp-24]
    jae .ucolstarts_done
    cmp qword [rbp-112],64
    jae .err11
    mov rax,[rbp-120]
    mov rcx,[rbp-40]
    shl rax,cl
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_COL_STARTS]
    mov [rdx+rcx*4],eax
    inc qword [rbp-112]
    mov rax,[rbp-104]
    add [rbp-120],rax
    jmp .ucolstarts
.ucolstarts_done:
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_COL_STARTS]
    mov rax,[rbp-8]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-112]
    mov [r12+AV_TILE_COLS],eax
    ; --- uniforme : lignes
    mov rax,[rbp-96]
    mov ecx,[r12+AV_TILE_COLS_LOG2]
    sub rax,rcx
    jns .minrows
    xor eax,eax
.minrows:
    mov [r12+AV_TILE_ROWS_LOG2],eax
.urowloop:
    mov eax,[r12+AV_TILE_ROWS_LOG2]
    cmp rax,[rbp-88]
    jae .urowdone
    AVF 1
    test eax,eax
    jz .urowdone
    inc dword [r12+AV_TILE_ROWS_LOG2]
    jmp .urowloop
.urowdone:
    mov ecx,[r12+AV_TILE_ROWS_LOG2]
    mov eax,1
    shl eax,cl
    mov rcx,rax
    mov rax,[rbp-32]
    lea rax,[rax+rcx-1]
    mov ecx,[r12+AV_TILE_ROWS_LOG2]
    shr rax,cl
    mov [rbp-104],rax           ; tileHeightSb
    mov qword [rbp-112],0
    mov qword [rbp-120],0
.urowstarts:
    mov rax,[rbp-120]
    cmp rax,[rbp-32]
    jae .urowstarts_done
    cmp qword [rbp-112],64
    jae .err11
    mov rax,[rbp-120]
    mov rcx,[rbp-40]
    shl rax,cl
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_ROW_STARTS]
    mov [rdx+rcx*4],eax
    inc qword [rbp-112]
    mov rax,[rbp-104]
    add [rbp-120],rax
    jmp .urowstarts
.urowstarts_done:
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_ROW_STARTS]
    mov rax,[rbp-16]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-112]
    mov [r12+AV_TILE_ROWS],eax
    jmp .tail
.nonuniform:
    mov qword [rbp-128],0       ; widestTileSb
    mov qword [rbp-120],0       ; startSb
    mov qword [rbp-112],0       ; i
.nucolloop:
    mov rax,[rbp-120]
    cmp rax,[rbp-24]
    jae .nucoldone
    cmp qword [rbp-112],64
    jae .err11
    mov rax,[rbp-120]
    mov rcx,[rbp-40]
    shl rax,cl
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_COL_STARTS]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-24]
    sub rax,[rbp-120]
    cmp rax,[rbp-56]
    jbe .nucolmax
    mov rax,[rbp-56]
.nucolmax:
    mov rdx,rax                 ; maxWidth
    mov rcx,r12
    call AvBrNs
    inc rax                     ; sizeSb
    cmp rax,[rbp-128]
    jbe .nucolwid
    mov [rbp-128],rax
.nucolwid:
    add [rbp-120],rax
    inc qword [rbp-112]
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    jmp .nucolloop
.nucoldone:
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_COL_STARTS]
    mov rax,[rbp-8]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-112]
    mov [r12+AV_TILE_COLS],eax
    mov edx,eax
    mov ecx,1
    call AvTileLog2
    mov [r12+AV_TILE_COLS_LOG2],eax
    cmp qword [rbp-96],0
    je .nuarea_full
    mov rax,[rbp-24]
    imul rax,[rbp-32]
    mov rcx,[rbp-96]
    inc rcx
    shr rax,cl
    jmp .nuarea
.nuarea_full:
    mov rax,[rbp-24]
    imul rax,[rbp-32]
.nuarea:
    xor edx,edx
    div qword [rbp-128]         ; maxTileHeightSb = area/widest
    test rax,rax
    jnz .numaxh
    mov eax,1
.numaxh:
    mov [rbp-136],rax
    mov qword [rbp-120],0
    mov qword [rbp-112],0
.nurowloop:
    mov rax,[rbp-120]
    cmp rax,[rbp-32]
    jae .nurowdone
    cmp qword [rbp-112],64
    jae .err11
    mov rax,[rbp-120]
    mov rcx,[rbp-40]
    shl rax,cl
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_ROW_STARTS]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-32]
    sub rax,[rbp-120]
    cmp rax,[rbp-136]
    jbe .nurowmax
    mov rax,[rbp-136]
.nurowmax:
    mov rdx,rax
    mov rcx,r12
    call AvBrNs
    inc rax
    add [rbp-120],rax
    inc qword [rbp-112]
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    jmp .nurowloop
.nurowdone:
    mov rcx,[rbp-112]
    lea rdx,[r12+AV_MI_ROW_STARTS]
    mov rax,[rbp-16]
    mov [rdx+rcx*4],eax
    mov rax,[rbp-112]
    mov [r12+AV_TILE_ROWS],eax
    mov edx,eax
    mov ecx,1
    call AvTileLog2
    mov [r12+AV_TILE_ROWS_LOG2],eax
.tail:
    cmp dword [r12+AV_TILE_COLS],64
    ja .err11
    cmp dword [r12+AV_TILE_ROWS],64
    ja .err11
    mov eax,[r12+AV_TILE_COLS]
    imul eax,[r12+AV_TILE_ROWS]
    cmp eax,4096
    ja .err11
    cmp dword [r12+AV_TILE_COLS_LOG2],0
    jne .ctx
    cmp dword [r12+AV_TILE_ROWS_LOG2],0
    jne .ctx
    mov dword [r12+AV_CTX_TILE_ID],0
    mov dword [r12+AV_TILE_SIZE_BYTES],1
    jmp .checkctx
.ctx:
    mov edx,[r12+AV_TILE_ROWS_LOG2]
    add edx,[r12+AV_TILE_COLS_LOG2]
    mov rcx,r12
    call AvBrF
    mov [r12+AV_CTX_TILE_ID],eax
    AVF 2
    inc eax
    mov [r12+AV_TILE_SIZE_BYTES],eax
.checkctx:
    mov eax,[r12+AV_TILE_COLS]
    imul eax,[r12+AV_TILE_ROWS]
    cmp [r12+AV_CTX_TILE_ID],eax
    jae .err11
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    xor eax,eax
    leave
    ret
.err11:
    mov eax,11
    leave
    ret

; AvReadDeltaQ() -> eax signe
AvReadDeltaQ:
    push rbp
    mov rbp,rsp
    sub rsp,32
    AVF 1
    test eax,eax
    jz .zero
    mov rcx,r12
    mov edx,7
    call AvBrSu
    leave
    ret
.zero:
    xor eax,eax
    leave
    ret

; AvQuantization() ; br initialise
AvQuantization:
    push rbp
    mov rbp,rsp
    sub rsp,64
    AVFS AV_BASE_Q,8
    call AvReadDeltaQ
    mov [r12+AV_DELTA_Q],eax
    mov dword [r12+AV_DELTA_Q+4],0
    mov dword [r12+AV_DELTA_Q+8],0
    mov dword [r12+AV_DELTA_Q+12],0
    mov dword [r12+AV_DELTA_Q+16],0
    cmp dword [r12+AV_NUM_PLANES],1
    jbe .qmatrix
    mov qword [rbp-8],0         ; diff_uv_delta
    cmp dword [r12+AV_SEPARATE_UV],0
    je .uv
    AVF 1
    mov [rbp-8],rax
.uv:
    call AvReadDeltaQ
    mov [r12+AV_DELTA_Q+4],eax
    call AvReadDeltaQ
    mov [r12+AV_DELTA_Q+8],eax
    cmp qword [rbp-8],0
    je .uvcopy
    call AvReadDeltaQ
    mov [r12+AV_DELTA_Q+12],eax
    call AvReadDeltaQ
    mov [r12+AV_DELTA_Q+16],eax
    jmp .qmatrix
.uvcopy:
    mov eax,[r12+AV_DELTA_Q+4]
    mov [r12+AV_DELTA_Q+12],eax
    mov eax,[r12+AV_DELTA_Q+8]
    mov [r12+AV_DELTA_Q+16],eax
.qmatrix:
    AVFS AV_USING_QMATRIX,1
    cmp eax,0
    je .done
    AVFS AV_QM_Y,4
    AVFS AV_QM_U,4
    cmp dword [r12+AV_SEPARATE_UV],0
    je .qmcopy
    AVFS AV_QM_V,4
    jmp .done
.qmcopy:
    mov eax,[r12+AV_QM_U]
    mov [r12+AV_QM_V],eax
.done:
    leave
    ret

; AvSegmentation() ; br initialise
AvSegmentation:
    push rbp
    mov rbp,rsp
    sub rsp,128
    AVFS AV_SEG_ENABLED,1
    cmp eax,0
    je .done
    cmp dword [r12+AV_PRIMARY_REF],7
    je .primnone
    AVFS AV_SEG_UPDATE_MAP,1
    cmp eax,0
    je .upddata
    AVFS AV_SEG_TEMPORAL,1
.upddata:
    AVFS AV_SEG_UPDATE_DATA,1
    jmp .data
.primnone:
    mov dword [r12+AV_SEG_UPDATE_MAP],1
    mov dword [r12+AV_SEG_TEMPORAL],0
    mov dword [r12+AV_SEG_UPDATE_DATA],1
.data:
    cmp dword [r12+AV_SEG_UPDATE_DATA],0
    je .done
    mov qword [rbp-8],0         ; i segment
.iloop:
    cmp qword [rbp-8],8
    jae .done
    mov qword [rbp-16],0        ; j feature
.jloop:
    cmp qword [rbp-16],8
    jae .inext
    AVF 1
    mov [rbp-24],rax            ; feature_enabled
    mov rax,[rbp-8]
    lea rax,[rax*8]
    add rax,[rbp-16]
    lea rcx,[r12+AV_SEG_FEATURE_EN]
    mov rdx,[rbp-24]
    mov [rcx+rax],dl
    cmp qword [rbp-24],0
    je .jnext
    ; bits/signe/max selon j : j0:8,s,255 j1-4:6,s,63 j5:3,ns,7 j6-7:0
    mov rax,[rbp-16]
    cmp rax,0
    je .j0
    cmp rax,5
    jb .j14
    je .j5
    mov qword [rbp-32],0        ; bits
    mov qword [rbp-40],0        ; signe
    mov qword [rbp-48],0        ; max
    jmp .read
.j0:
    mov qword [rbp-32],8
    mov qword [rbp-40],1
    mov qword [rbp-48],255
    jmp .read
.j14:
    mov qword [rbp-32],6
    mov qword [rbp-40],1
    mov qword [rbp-48],63
    jmp .read
.j5:
    mov qword [rbp-32],3
    mov qword [rbp-40],0
    mov qword [rbp-48],7
.read:
    cmp qword [rbp-40],0
    je .readu
    mov rdx,[rbp-32]
    inc rdx
    mov rcx,r12
    call AvBrSu
    movsxd rax,eax
    cmp rax,[rbp-48]
    jle .cliphi
    mov rax,[rbp-48]
.cliphi:
    mov rcx,[rbp-48]
    neg rcx
    cmp rax,rcx
    jge .store
    mov rax,rcx
    jmp .store
.readu:
    mov rdx,[rbp-32]
    mov rcx,r12
    call AvBrF
    cmp rax,[rbp-48]
    jbe .store
    mov rax,[rbp-48]
.store:
    mov rcx,[rbp-8]
    lea rcx,[rcx*8]
    add rcx,[rbp-16]
    lea rdx,[r12+AV_SEG_FEATURE_DATA]
    mov [rdx+rcx*4],eax
.jnext:
    inc qword [rbp-16]
    jmp .jloop
.inext:
    inc qword [rbp-8]
    jmp .iloop
.done:
    leave
    ret

; AvLoopFilter() ; br initialise (spec 5.11.?? loop_filter_params)
; v50 : niveaux/sharpness/delta_enabled deja stockes, deltas ref/mode
; desormais stockes (defauts setup_past_independence poses d'abord :
; exacts pour primary_ref=7 et coded_lossless/intrabc, seuls cas
; acceptes en aval ; un frame a primary_ref != 7 heriterait des
; deltas du frame precedent, hors sous-ensemble et refuse par avif3).
AvLoopFilter:
    push rbp
    mov rbp,rsp
    sub rsp,64
    ; defauts spec : ref [1,0,0,0,-1,0,-1,-1], mode [0,0]
    mov dword [r12+AV_LF_REF_DELTAS],1
    mov dword [r12+AV_LF_REF_DELTAS+4],0
    mov dword [r12+AV_LF_REF_DELTAS+8],0
    mov dword [r12+AV_LF_REF_DELTAS+12],0
    mov dword [r12+AV_LF_REF_DELTAS+16],-1
    mov dword [r12+AV_LF_REF_DELTAS+20],0
    mov dword [r12+AV_LF_REF_DELTAS+24],-1
    mov dword [r12+AV_LF_REF_DELTAS+28],-1
    mov dword [r12+AV_LF_MODE_DELTAS],0
    mov dword [r12+AV_LF_MODE_DELTAS+4],0
    mov dword [r12+AV_LF_DELTA_UPDATE],0
    cmp dword [r12+AV_CODED_LOSSLESS],0
    jne .lossless
    cmp dword [r12+AV_ALLOW_INTRABC],0
    je .read
.lossless:
    mov dword [r12+AV_LF_LEVEL],0
    mov dword [r12+AV_LF_LEVEL+4],0
    mov dword [r12+AV_LF_LEVEL+8],0
    mov dword [r12+AV_LF_LEVEL+12],0
    mov dword [r12+AV_LF_SHARPNESS],0
    mov dword [r12+AV_LF_DELTA_ENABLED],0
    jmp .done
.read:
    AVF 6
    mov [r12+AV_LF_LEVEL],eax
    mov [rbp-8],rax
    AVF 6
    mov [r12+AV_LF_LEVEL+4],eax
    or rax,[rbp-8]
    mov dword [r12+AV_LF_LEVEL+8],0
    mov dword [r12+AV_LF_LEVEL+12],0
    cmp dword [r12+AV_NUM_PLANES],1
    jbe .sharp
    test rax,rax
    jz .sharp
    AVF 6
    mov [r12+AV_LF_LEVEL+8],eax
    AVF 6
    mov [r12+AV_LF_LEVEL+12],eax
.sharp:
    AVFS AV_LF_SHARPNESS,3
    AVFS AV_LF_DELTA_ENABLED,1
    cmp eax,0
    je .done
    AVFS AV_LF_DELTA_UPDATE,1
    test eax,eax
    jz .done
    mov qword [rbp-16],0
.refloop:
    cmp qword [rbp-16],8
    jae .modeloop_init
    AVF 1
    test eax,eax
    jz .refnext
    mov rcx,r12
    mov edx,7
    call AvBrSu
    mov rcx,[rbp-16]
    mov [r12+AV_LF_REF_DELTAS+rcx*4],eax
.refnext:
    inc qword [rbp-16]
    jmp .refloop
.modeloop_init:
    mov qword [rbp-16],0
.modeloop:
    cmp qword [rbp-16],2
    jae .done
    AVF 1
    test eax,eax
    jz .modenext
    mov rcx,r12
    mov edx,7
    call AvBrSu
    mov rcx,[rbp-16]
    mov [r12+AV_LF_MODE_DELTAS+rcx*4],eax
.modenext:
    inc qword [rbp-16]
    jmp .modeloop
.done:
    leave
    ret

; AvCdef() ; br initialise
AvCdef:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov dword [r12+AV_CDEF_DAMPING],3
    cmp dword [r12+AV_CODED_LOSSLESS],0
    jne .done
    cmp dword [r12+AV_ALLOW_INTRABC],0
    jne .done
    cmp dword [r12+AV_ENABLE_CDEF],0
    je .done
    AVF 2
    add eax,3
    mov [r12+AV_CDEF_DAMPING],eax
    AVFS AV_CDEF_BITS,2
    mov ecx,eax
    mov eax,1
    shl eax,cl
    mov [rbp-8],rax             ; nombre de jeux de forces
    mov qword [rbp-16],0
.loop:
    mov rax,[rbp-16]
    cmp rax,[rbp-8]
    jae .done
    mov rax,[rbp-16]
    lea rax,[rax*4]
    mov [rbp-24],rax            ; index dword base
    AVF 4
    mov rcx,[rbp-24]
    lea rdx,[r12+AV_CDEF_STRENGTHS]
    mov [rdx+rcx*4],eax
    AVF 2
    cmp eax,3
    jne .ysec
    inc eax
.ysec:
    mov rcx,[rbp-24]
    lea rdx,[r12+AV_CDEF_STRENGTHS]
    mov [rdx+rcx*4+4],eax
    cmp dword [r12+AV_NUM_PLANES],1
    jbe .next
    AVF 4
    mov rcx,[rbp-24]
    lea rdx,[r12+AV_CDEF_STRENGTHS]
    mov [rdx+rcx*4+8],eax
    AVF 2
    cmp eax,3
    jne .uvsec
    inc eax
.uvsec:
    mov rcx,[rbp-24]
    lea rdx,[r12+AV_CDEF_STRENGTHS]
    mov [rdx+rcx*4+12],eax
.next:
    inc qword [rbp-16]
    jmp .loop
.done:
    leave
    ret

; AvLr() ; br initialise
AvLr:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp dword [r12+AV_ALL_LOSSLESS],0
    jne .done
    cmp dword [r12+AV_ALLOW_INTRABC],0
    jne .done
    cmp dword [r12+AV_ENABLE_RESTORATION],0
    je .done
    mov qword [rbp-8],0         ; uses_chroma_lr
    mov qword [rbp-16],0        ; i plan
.loop:
    mov rax,[rbp-16]
    mov ecx,[r12+AV_NUM_PLANES]
    cmp rax,rcx
    jae .shift
    AVF 2
    ; remap {0,3,1,2}
    cmp eax,1
    je .remap3
    cmp eax,2
    je .remap1
    cmp eax,3
    je .remap2
    xor eax,eax
    jmp .store
.remap3:
    mov eax,3
    jmp .store
.remap1:
    mov eax,1
    jmp .store
.remap2:
    mov eax,2
.store:
    mov rcx,[rbp-16]
    lea rdx,[r12+AV_LR_TYPE]
    mov [rdx+rcx*4],eax
    test eax,eax
    jz .next
    mov dword [r12+AV_USES_LR],1
    cmp qword [rbp-16],0
    je .next
    mov qword [rbp-8],1
.next:
    inc qword [rbp-16]
    jmp .loop
.shift:
    cmp dword [r12+AV_USES_LR],0
    je .done
    cmp dword [r12+AV_USE128],0
    je .shift64
    AVF 1
    inc eax
    mov [r12+AV_LR_UNIT_SHIFT],eax
    jmp .uvshift
.shift64:
    AVF 1
    mov [r12+AV_LR_UNIT_SHIFT],eax
    test eax,eax
    jz .uvshift
    AVF 1
    add [r12+AV_LR_UNIT_SHIFT],eax
.uvshift:
    cmp dword [r12+AV_SUBSX],0
    je .done
    cmp dword [r12+AV_SUBSY],0
    je .done
    cmp qword [rbp-8],0
    je .done
    AVFS AV_LR_UV_SHIFT,1
.done:
    leave
    ret

; AvFilmGrain(rcx=showable) ; br initialise
; v55 : parametres complets stockes dans info+4096 (voir en-tete),
; validation de conformite (spec 6.8.20) -> AV_GRAIN_VALID. Les
; bits sont toujours consommes exactement comme la syntaxe, meme
; si les parametres sont non conformes (refus propre en couverture,
; jamais de division par zero dans la LUT ni de debordement de
; stockage : points au-dela de 14/10 lus mais non stockes).
; Locaux : -8 showable -16 num_y -24 i -32 chroma_from_luma
; -40 num_cb -48 num_cr -56 lag -64 numPosLuma -72 numPosChroma
; -80 valid -88 prev_x -96 x courant
AvFilmGrain:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    cmp dword [r12+AV_FILM_GRAIN_PRESENT],0
    je .done
    cmp dword [r12+AV_SHOW_FRAME],0
    jne .apply
    cmp qword [rbp-8],0
    je .done
.apply:
    AVFS AV_APPLY_GRAIN,1
    cmp eax,0
    je .done
    AVFS AV_GRAIN_SEED,16
    mov dword [r12+AV_GRAIN_UPDATE],1
    cmp dword [r12+AV_FRAME_TYPE],1
    jne .points
    AVFS AV_GRAIN_UPDATE,1
    test eax,eax
    jnz .points
    AVF 3                       ; film_grain_params_ref_idx : parametres
    jmp .done                   ; d'une frame de reference, non
                                ; disponibles (intra seul accepte) :
                                ; grain_valid reste 0 -> refus propre
.points:
    mov qword [rbp-80],1        ; valid
    AVF 4
    mov [rbp-16],rax            ; num_y_points
    mov [r12+AV_GRAIN_NUM_Y],eax
    cmp rax,14
    jbe .yok
    mov qword [rbp-80],0
.yok:
    mov qword [rbp-24],0
    mov qword [rbp-88],-1       ; prev_x
.yloop:
    mov rax,[rbp-24]
    cmp rax,[rbp-16]
    jae .chromaflag
    AVF 8
    mov [rbp-96],rax
    cmp rax,[rbp-88]
    jg .yinc
    mov qword [rbp-80],0        ; x non strictement croissant
.yinc:
    mov rax,[rbp-96]
    mov [rbp-88],rax
    cmp qword [rbp-24],14
    jae .yscale
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_Y_VAL+rcx],al
.yscale:
    AVF 8
    cmp qword [rbp-24],14
    jae .ynext
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_Y_SCALE+rcx],al
.ynext:
    inc qword [rbp-24]
    jmp .yloop
.chromaflag:
    mov qword [rbp-32],0        ; chroma_scaling_from_luma
    cmp dword [r12+AV_MONO],0
    jne .cbpoints
    AVF 1
    mov [rbp-32],rax
    mov [r12+AV_GRAIN_CHROMA_FROM_LUMA],eax
.cbpoints:
    mov qword [rbp-40],0        ; num_cb_points
    mov qword [rbp-48],0        ; num_cr_points
    cmp dword [r12+AV_MONO],0
    jne .scaling
    cmp qword [rbp-32],0
    jne .scaling
    cmp dword [r12+AV_SUBSX],0
    je .readcb
    cmp dword [r12+AV_SUBSY],0
    je .readcb
    cmp qword [rbp-16],0
    je .scaling
.readcb:
    AVF 4
    mov [rbp-40],rax
    mov [r12+AV_GRAIN_NUM_CB],eax
    cmp rax,10
    jbe .cbok
    mov qword [rbp-80],0
.cbok:
    mov qword [rbp-24],0
    mov qword [rbp-88],-1
.cbloop:
    mov rax,[rbp-24]
    cmp rax,[rbp-40]
    jae .readcr
    AVF 8
    mov [rbp-96],rax
    cmp rax,[rbp-88]
    jg .cbinc
    mov qword [rbp-80],0
.cbinc:
    mov rax,[rbp-96]
    mov [rbp-88],rax
    cmp qword [rbp-24],10
    jae .cbscale
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_CB_VAL+rcx],al
.cbscale:
    AVF 8
    cmp qword [rbp-24],10
    jae .cbnext
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_CB_SCALE+rcx],al
.cbnext:
    inc qword [rbp-24]
    jmp .cbloop
.readcr:
    AVF 4
    mov [rbp-48],rax
    mov [r12+AV_GRAIN_NUM_CR],eax
    cmp rax,10
    jbe .crok
    mov qword [rbp-80],0
.crok:
    mov qword [rbp-24],0
    mov qword [rbp-88],-1
.crloop:
    mov rax,[rbp-24]
    cmp rax,[rbp-48]
    jae .scaling
    AVF 8
    mov [rbp-96],rax
    cmp rax,[rbp-88]
    jg .crinc
    mov qword [rbp-80],0
.crinc:
    mov rax,[rbp-96]
    mov [rbp-88],rax
    cmp qword [rbp-24],10
    jae .crscale
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_CR_VAL+rcx],al
.crscale:
    AVF 8
    cmp qword [rbp-24],10
    jae .crnext
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_CR_SCALE+rcx],al
.crnext:
    inc qword [rbp-24]
    jmp .crloop
.scaling:
    ; 4:2:0 : num_cb et num_cr tous deux nuls ou tous deux non
    ; nuls (spec 6.8.20), hors chroma_scaling_from_luma/mono.
    cmp dword [r12+AV_MONO],0
    jne .scaling2
    cmp qword [rbp-32],0
    jne .scaling2
    cmp dword [r12+AV_SUBSX],0
    je .scaling2
    cmp dword [r12+AV_SUBSY],0
    je .scaling2
    cmp qword [rbp-40],0
    je .cbzero
    cmp qword [rbp-48],0
    jne .scaling2
    mov qword [rbp-80],0
    jmp .scaling2
.cbzero:
    cmp qword [rbp-48],0
    je .scaling2
    mov qword [rbp-80],0
.scaling2:
    AVFS AV_GRAIN_SCALING_M8,2  ; grain_scaling_minus_8
    AVFS AV_GRAIN_AR_LAG,2      ; ar_coeff_lag
    mov [rbp-56],rax
    lea rax,[rax*2]
    mov rcx,[rbp-56]
    inc rcx
    imul rax,rcx                ; numPosLuma = 2*lag*(lag+1)
    mov [rbp-64],rax
    cmp qword [rbp-16],0
    je .poschroma_eq
    lea rax,[rax+1]
    mov [rbp-72],rax            ; numPosChroma
    mov qword [rbp-24],0
.ar_y_loop:
    mov rax,[rbp-24]
    cmp rax,[rbp-64]
    jae .ar_cb
    AVF 8
    mov rcx,[rbp-24]            ; <= 23 (lag <= 3)
    mov [r12+AV_GRAIN_AR_Y+rcx],al
    inc qword [rbp-24]
    jmp .ar_y_loop
.poschroma_eq:
    mov rax,[rbp-64]
    mov [rbp-72],rax
.ar_cb:
    cmp qword [rbp-32],0
    jne .ar_cb_read
    cmp qword [rbp-40],0
    je .ar_cr
.ar_cb_read:
    mov qword [rbp-24],0
.ar_cb_loop:
    mov rax,[rbp-24]
    cmp rax,[rbp-72]
    jae .ar_cr
    AVF 8
    mov rcx,[rbp-24]            ; <= 24
    mov [r12+AV_GRAIN_AR_CB+rcx],al
    inc qword [rbp-24]
    jmp .ar_cb_loop
.ar_cr:
    cmp qword [rbp-32],0
    jne .ar_cr_read
    cmp qword [rbp-48],0
    je .shifts
.ar_cr_read:
    mov qword [rbp-24],0
.ar_cr_loop:
    mov rax,[rbp-24]
    cmp rax,[rbp-72]
    jae .shifts
    AVF 8
    mov rcx,[rbp-24]
    mov [r12+AV_GRAIN_AR_CR+rcx],al
    inc qword [rbp-24]
    jmp .ar_cr_loop
.shifts:
    AVFS AV_GRAIN_AR_SHIFT_M6,2
    AVFS AV_GRAIN_SCALE_SHIFT,2
    cmp qword [rbp-40],0
    je .crmult
    AVFS AV_GRAIN_CB_MULT,8
    AVFS AV_GRAIN_CB_LUMA_MULT,8
    AVFS AV_GRAIN_CB_OFFSET,9
.crmult:
    cmp qword [rbp-48],0
    je .flags
    AVFS AV_GRAIN_CR_MULT,8
    AVFS AV_GRAIN_CR_LUMA_MULT,8
    AVFS AV_GRAIN_CR_OFFSET,9
.flags:
    AVFS AV_GRAIN_OVERLAP,1
    AVFS AV_GRAIN_CLIP,1
    mov rax,[rbp-80]
    mov [r12+AV_GRAIN_VALID],eax
.done:
    leave
    ret

; AvParseTileGroup(rcx=payload ptr, rdx=len, r8=item_rel) -> eax 0/12/13
; Localise les tuiles (offsets/longueurs relatifs aux donnees de l'item),
; verifie que les tailles somment exactement au payload.
AvParseTileGroup:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov eax,[r12+AV_TILE_COLS]
    imul eax,[r12+AV_TILE_ROWS]
    mov [rbp-32],rax            ; NumTiles
    test eax,eax
    jz .err12
    mov r8,rdx
    mov rdx,rcx
    mov rcx,r12
    call AvBrInit
    mov qword [rbp-40],0        ; present flag
    cmp qword [rbp-32],1
    je .range
    AVF 1
    mov [rbp-40],rax
.range:
    cmp qword [rbp-32],1
    je .fullrange
    cmp qword [rbp-40],0
    je .fullrange
    mov edx,[r12+AV_TILE_COLS_LOG2]
    add edx,[r12+AV_TILE_ROWS_LOG2]
    mov rcx,r12
    call AvBrF
    mov [rbp-48],rax            ; tg_start
    mov edx,[r12+AV_TILE_COLS_LOG2]
    add edx,[r12+AV_TILE_ROWS_LOG2]
    mov rcx,r12
    call AvBrF
    mov [rbp-56],rax            ; tg_end
    jmp .rangecheck
.fullrange:
    mov qword [rbp-48],0
    mov rax,[rbp-32]
    dec rax
    mov [rbp-56],rax
.rangecheck:
    cmp dword [r12+AV_BR_ERR],0
    jne .err12
    mov rax,[rbp-48]
    cmp rax,[rbp-56]
    ja .err12
    mov rax,[rbp-56]
    cmp rax,[rbp-32]
    jae .err12
    mov rcx,r12
    call AvBrAlign
    test eax,eax
    jz .err13
    mov rax,[r12+AV_BR_BITPOS]
    shr rax,3
    mov [rbp-64],rax            ; pos
    cmp qword [r12+AV_TG_LEN],0
    jne .tgset
    mov rax,[rbp-24]
    mov [r12+AV_TG_OFF],rax
    mov rax,[rbp-16]
    mov [r12+AV_TG_LEN],rax
.tgset:
    mov rax,[rbp-48]
    mov [r12+AV_TILE_START],eax
    mov rax,[rbp-56]
    mov [r12+AV_TILE_END],eax
    mov rax,[rbp-16]
    sub rax,[rbp-64]
    mov [rbp-72],rax            ; remaining
    mov rax,[rbp-48]
    mov [rbp-80],rax            ; t
.tileloop:
    mov rax,[rbp-80]
    cmp rax,[rbp-56]
    ja .done
    cmp rax,[rbp-56]
    je .lasttile
    mov eax,[r12+AV_TILE_SIZE_BYTES]
    mov [rbp-88],rax            ; tsb
    cmp [rbp-72],rax
    jb .err12
    ; tile_size = le(tsb) + 1
    mov rax,[rbp-8]
    add rax,[rbp-64]
    xor ecx,ecx                 ; valeur
    xor edx,edx                 ; i octet
.leloop:
    cmp rdx,[rbp-88]
    jae .ledone
    movzx r8d,byte [rax+rdx]
    push rcx
    lea rcx,[rdx*8]
    shl r8,cl
    pop rcx
    or rcx,r8
    inc rdx
    jmp .leloop
.ledone:
    lea rax,[rcx+1]
    mov [rbp-96],rax            ; tile_size
    mov rax,[rbp-64]
    add rax,[rbp-88]
    mov [rbp-104],rax           ; tile_off (rel payload)
    mov rax,[rbp-72]
    sub rax,[rbp-88]
    cmp [rbp-96],rax
    ja .err12
    mov rax,[rbp-96]
    add rax,[rbp-88]
    sub [rbp-72],rax
    mov rax,[rbp-104]
    add rax,[rbp-96]
    mov [rbp-64],rax            ; pos suivant
    jmp .storetile
.lasttile:
    mov rax,[rbp-72]
    mov [rbp-96],rax
    mov rax,[rbp-64]
    mov [rbp-104],rax
.storetile:
    cmp qword [rbp-96],0
    je .err12
    ; v51 : stockage par tile_id (groupes multiples, ordre quelconque),
    ; pas par ordre de localisation ; table = 32 premieres tuiles.
    cmp qword [rbp-80],32
    jae .countonly
    mov rax,[rbp-80]
    lea rcx,[r12+AV_TILES]
    lea rdx,[rax*2]
    lea rcx,[rcx+rdx*8]
    mov rax,[rbp-24]
    add rax,[rbp-104]
    mov [rcx],rax
    mov rax,[rbp-96]
    mov [rcx+8],rax
.countonly:
    inc dword [r12+AV_TILES_LOCATED]
    inc qword [rbp-80]
    jmp .tileloop
.done:
    xor eax,eax
    leave
    ret
.err12:
    mov eax,12
    leave
    ret
.err13:
    mov eax,13
    leave
    ret

; AvParseFrameHdr(rcx=payload ptr, rdx=len, r8=is_frame_obu, r9=item_rel)
; -> eax 0/11/12/13. Frame intra : parametres complets jusqu'au film
; grain, puis tuiles (frame OBU) ou trailing bits (frame header OBU).
; Frame inter : type/show enregistres, frame_non_intra=1, arret propre.
AvParseFrameHdr:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp dword [r12+AV_SEQ_SEEN],0
    je .err11                   ; frame sans sequence header (ni av1C)
    mov r8,rdx
    mov rdx,rcx
    mov rcx,r12
    call AvBrInit
    mov eax,[r12+AV_ADD_FID_M1]
    add eax,[r12+AV_DELTA_FID_M2]
    add eax,3
    mov [rbp-40],rax            ; idLen
    mov qword [rbp-48],0        ; showable
    mov qword [rbp-56],0        ; frame_intra
    cmp dword [r12+AV_REDUCED],0
    je .notreduced
    mov dword [r12+AV_SHOW_EXISTING],0
    mov dword [r12+AV_FRAME_TYPE],0
    mov dword [r12+AV_SHOW_FRAME],1
    mov qword [rbp-56],1
    mov dword [r12+AV_ERROR_RESILIENT],1
    jmp .disablecdf
.notreduced:
    AVFS AV_SHOW_EXISTING,1
    cmp eax,0
    je .frametype
    AVF 3
    cmp dword [r12+AV_DECODER_MODEL_PRESENT],0
    je .showex_fid
    cmp dword [r12+AV_EQUAL_PIC_INTERVAL],0
    jne .showex_fid
    mov edx,[r12+AV_FRAME_PRES_LEN_M1]
    inc edx
    mov rcx,r12
    call AvBrF
.showex_fid:
    cmp dword [r12+AV_FRAME_ID_PRESENT],0
    je .showex_done
    mov rdx,[rbp-40]
    mov rcx,r12
    call AvBrF
.showex_done:
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    xor eax,eax
    leave
    ret
.frametype:
    AVFS AV_FRAME_TYPE,2
    cmp eax,0
    je .intra
    cmp eax,2
    jne .showframe
.intra:
    mov qword [rbp-56],1
.showframe:
    AVFS AV_SHOW_FRAME,1
    cmp eax,0
    je .showable_read
    cmp dword [r12+AV_DECODER_MODEL_PRESENT],0
    je .showable_derived
    cmp dword [r12+AV_EQUAL_PIC_INTERVAL],0
    jne .showable_derived
    mov edx,[r12+AV_FRAME_PRES_LEN_M1]
    inc edx
    mov rcx,r12
    call AvBrF
.showable_derived:
    cmp dword [r12+AV_FRAME_TYPE],0
    je .showable0
    mov qword [rbp-48],1
    jmp .errres
.showable0:
    mov qword [rbp-48],0
    jmp .errres
.showable_read:
    AVF 1
    mov [rbp-48],rax
.errres:
    cmp dword [r12+AV_FRAME_TYPE],3
    je .errres1
    cmp dword [r12+AV_FRAME_TYPE],0
    jne .errres_read
    cmp dword [r12+AV_SHOW_FRAME],0
    je .errres_read
.errres1:
    mov dword [r12+AV_ERROR_RESILIENT],1
    jmp .disablecdf
.errres_read:
    AVFS AV_ERROR_RESILIENT,1
.disablecdf:
    mov rax,[rbp-48]
    mov [r12+AV_SHOWABLE],eax
    AVFS AV_DISABLE_CDF,1
    cmp dword [r12+AV_SEQ_FORCE_SCT],2
    jne .sct_forced
    AVFS AV_ALLOW_SCT,1
    jmp .imv
.sct_forced:
    mov eax,[r12+AV_SEQ_FORCE_SCT]
    mov [r12+AV_ALLOW_SCT],eax
.imv:
    cmp dword [r12+AV_ALLOW_SCT],0
    je .imv0
    cmp dword [r12+AV_SEQ_FORCE_IMV],2
    jne .imv_forced
    AVFS AV_FORCE_INT_MV,1
    jmp .imv_intra
.imv_forced:
    mov eax,[r12+AV_SEQ_FORCE_IMV]
    mov [r12+AV_FORCE_INT_MV],eax
    jmp .imv_intra
.imv0:
    mov dword [r12+AV_FORCE_INT_MV],0
.imv_intra:
    cmp qword [rbp-56],0
    je .curfid
    mov dword [r12+AV_FORCE_INT_MV],1
.curfid:
    cmp dword [r12+AV_FRAME_ID_PRESENT],0
    je .override
    mov rdx,[rbp-40]
    mov rcx,r12
    call AvBrF
.override:
    cmp dword [r12+AV_FRAME_TYPE],3
    je .override1
    cmp dword [r12+AV_REDUCED],0
    je .override_read
    mov dword [r12+AV_FRAME_SIZE_OVERRIDE],0
    jmp .orderhint
.override1:
    mov dword [r12+AV_FRAME_SIZE_OVERRIDE],1
    jmp .orderhint
.override_read:
    AVFS AV_FRAME_SIZE_OVERRIDE,1
.orderhint:
    mov edx,[r12+AV_ORDER_HINT_BITS]
    mov rcx,r12
    call AvBrF
    mov [r12+AV_ORDER_HINT],eax
    cmp qword [rbp-56],0
    jne .primref_none
    cmp dword [r12+AV_ERROR_RESILIENT],0
    jne .primref_none
    AVFS AV_PRIMARY_REF,3
    jmp .bufremoval
.primref_none:
    mov dword [r12+AV_PRIMARY_REF],7
.bufremoval:
    cmp dword [r12+AV_DECODER_MODEL_PRESENT],0
    je .refresh
    AVF 1
    test eax,eax
    jz .refresh
    mov qword [rbp-64],0
.bufloop:
    mov rax,[rbp-64]
    mov ecx,[r12+AV_OP_CNT_M1]
    cmp rax,rcx
    ja .refresh
    lea rcx,[r12+AV_OP_DMP]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .bufnext
    mov rax,[rbp-64]
    lea rcx,[r12+AV_OP_IDC]
    mov eax,[rcx+rax*4]
    test eax,eax
    jz .bufread
    test eax,1
    jz .bufnext
    test eax,0x100
    jz .bufnext
.bufread:
    mov edx,[r12+AV_BUF_REMOVAL_LEN_M1]
    inc edx
    mov rcx,r12
    call AvBrF
.bufnext:
    inc qword [rbp-64]
    jmp .bufloop
.refresh:
    cmp dword [r12+AV_FRAME_TYPE],3
    je .refresh_all
    cmp dword [r12+AV_FRAME_TYPE],0
    jne .refresh_read
    cmp dword [r12+AV_SHOW_FRAME],0
    je .refresh_read
.refresh_all:
    mov dword [r12+AV_REFRESH_FLAGS],0xFF
    jmp .refhints
.refresh_read:
    AVFS AV_REFRESH_FLAGS,8
.refhints:
    cmp qword [rbp-56],0
    je .refhints_check
    cmp dword [r12+AV_REFRESH_FLAGS],0xFF
    je .intra_check
.refhints_check:
    cmp dword [r12+AV_ERROR_RESILIENT],0
    je .intra_check
    cmp dword [r12+AV_ENABLE_ORDER_HINT],0
    je .intra_check
    mov qword [rbp-64],0
.refhintloop:
    cmp qword [rbp-64],8
    jae .intra_check
    mov edx,[r12+AV_ORDER_HINT_BITS]
    mov rcx,r12
    call AvBrF
    inc qword [rbp-64]
    jmp .refhintloop
.intra_check:
    cmp qword [rbp-56],0
    jne .framesize
    mov dword [r12+AV_FRAME_NON_INTRA],1
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    xor eax,eax
    leave
    ret
.framesize:
    cmp dword [r12+AV_FRAME_SIZE_OVERRIDE],0
    je .fs_max
    mov edx,[r12+AV_FRAME_W_BITS]
    mov rcx,r12
    call AvBrF
    inc eax
    mov [r12+AV_FRAME_W],eax
    mov edx,[r12+AV_FRAME_H_BITS]
    mov rcx,r12
    call AvBrF
    inc eax
    mov [r12+AV_FRAME_H],eax
    jmp .superres
.fs_max:
    mov eax,[r12+AV_MAX_FRAME_W]
    mov [r12+AV_FRAME_W],eax
    mov eax,[r12+AV_MAX_FRAME_H]
    mov [r12+AV_FRAME_H],eax
.superres:
    mov dword [r12+AV_SUPERRES_DENOM],8
    cmp dword [r12+AV_ENABLE_SUPERRES],0
    je .superres_done
    AVF 1
    test eax,eax
    jz .superres_done
    AVF 3
    add eax,9
    mov [r12+AV_SUPERRES_DENOM],eax
.superres_done:
    mov eax,[r12+AV_FRAME_W]
    mov [r12+AV_UPSCALED_W],eax
    lea eax,[rax*8]
    mov ecx,[r12+AV_SUPERRES_DENOM]
    shr ecx,1
    add eax,ecx
    xor edx,edx
    div dword [r12+AV_SUPERRES_DENOM]
    mov [r12+AV_FRAME_W],eax
    cmp dword [r12+AV_FRAME_W],0
    je .err11
    cmp dword [r12+AV_FRAME_H],0
    je .err11
    ; render_size
    AVF 1
    test eax,eax
    jz .render_same
    AVF 16
    inc eax
    mov [r12+AV_RENDER_W],eax
    AVF 16
    inc eax
    mov [r12+AV_RENDER_H],eax
    jmp .intrabc
.render_same:
    mov eax,[r12+AV_UPSCALED_W]
    mov [r12+AV_RENDER_W],eax
    mov eax,[r12+AV_FRAME_H]
    mov [r12+AV_RENDER_H],eax
.intrabc:
    mov dword [r12+AV_ALLOW_INTRABC],0
    cmp dword [r12+AV_ALLOW_SCT],0
    je .cdfend
    mov eax,[r12+AV_UPSCALED_W]
    cmp eax,[r12+AV_FRAME_W]
    jne .cdfend
    AVFS AV_ALLOW_INTRABC,1
.cdfend:
    cmp dword [r12+AV_REDUCED],0
    jne .tileinfo
    cmp dword [r12+AV_DISABLE_CDF],0
    jne .tileinfo
    AVF 1                       ; disable_frame_end_update_cdf
.tileinfo:
    call AvTileInfo
    test eax,eax
    jnz .ret
    call AvQuantization
    call AvSegmentation
    mov dword [r12+AV_DELTA_Q_PRESENT],0
    mov dword [r12+AV_DELTA_Q_RES],0
    cmp dword [r12+AV_BASE_Q],0
    je .deltalf
    AVFS AV_DELTA_Q_PRESENT,1
    cmp eax,0
    je .deltalf
    AVFS AV_DELTA_Q_RES,2       ; delta_q_res
.deltalf:
    mov dword [r12+AV_DELTA_LF_PRESENT],0
    mov dword [r12+AV_DELTA_LF_RES],0
    mov dword [r12+AV_DELTA_LF_MULTI],0
    cmp dword [r12+AV_DELTA_Q_PRESENT],0
    je .lossless
    cmp dword [r12+AV_ALLOW_INTRABC],0
    jne .lossless
    AVFS AV_DELTA_LF_PRESENT,1  ; delta_lf_present (v50 : stocke, refuse en aval)
    test eax,eax
    jz .lossless
    AVFS AV_DELTA_LF_RES,2
    AVFS AV_DELTA_LF_MULTI,1
.lossless:
    mov dword [r12+AV_CODED_LOSSLESS],1
    mov qword [rbp-64],0        ; segmentId
.segloop:
    cmp qword [rbp-64],8
    jae .alllossless
    mov eax,[r12+AV_BASE_Q]
    cmp dword [r12+AV_SEG_ENABLED],0
    je .qindex
    mov rcx,[rbp-64]
    lea rcx,[rcx*8]
    lea rdx,[r12+AV_SEG_FEATURE_DATA]
    add eax,[rdx+rcx*4]
    cmp eax,0
    jge .qhi
    xor eax,eax
.qhi:
    cmp eax,255
    jbe .qindex
    mov eax,255
.qindex:
    test eax,eax
    jnz .notlossless
    cmp dword [r12+AV_DELTA_Q],0
    jne .notlossless
    cmp dword [r12+AV_DELTA_Q+4],0
    jne .notlossless
    cmp dword [r12+AV_DELTA_Q+8],0
    jne .notlossless
    cmp dword [r12+AV_DELTA_Q+12],0
    jne .notlossless
    cmp dword [r12+AV_DELTA_Q+16],0
    jne .notlossless
    jmp .segnext
.notlossless:
    mov dword [r12+AV_CODED_LOSSLESS],0
.segnext:
    inc qword [rbp-64]
    jmp .segloop
.alllossless:
    mov dword [r12+AV_ALL_LOSSLESS],0
    cmp dword [r12+AV_CODED_LOSSLESS],0
    je .filters
    mov eax,[r12+AV_FRAME_W]
    cmp eax,[r12+AV_UPSCALED_W]
    jne .filters
    mov dword [r12+AV_ALL_LOSSLESS],1
.filters:
    call AvLoopFilter
    call AvCdef
    call AvLr
    cmp dword [r12+AV_CODED_LOSSLESS],0
    je .txread
    mov dword [r12+AV_TX_MODE],0
    jmp .refmode
.txread:
    AVF 1
    test eax,eax
    jz .txlargest
    mov dword [r12+AV_TX_MODE],2
    jmp .refmode
.txlargest:
    mov dword [r12+AV_TX_MODE],1
.refmode:
    mov dword [r12+AV_REFERENCE_SELECT],0
    mov dword [r12+AV_SKIP_MODE_PRESENT],0
    mov dword [r12+AV_ALLOW_WARPED],0
    AVFS AV_REDUCED_TX_SET,1
    mov rcx,[rbp-48]
    call AvFilmGrain
    cmp dword [r12+AV_BR_ERR],0
    jne .err11
    cmp qword [rbp-24],0
    je .trailing
    mov rcx,r12
    call AvBrAlign
    test eax,eax
    jz .err13
    mov rax,[r12+AV_BR_BITPOS]
    shr rax,3
    mov [r12+AV_HEADER_BYTES_FRAME],eax
    mov [rbp-72],rax            ; headerBytes
    mov rax,[rbp-32]
    add rax,[rbp-72]
    mov [r12+AV_TG_OFF],rax
    mov rax,[rbp-16]
    sub rax,[rbp-72]
    mov [r12+AV_TG_LEN],rax
    mov rcx,[rbp-8]
    add rcx,[rbp-72]
    mov rdx,[r12+AV_TG_LEN]
    mov r8,[r12+AV_TG_OFF]
    call AvParseTileGroup
    leave
    ret
.trailing:
    mov rcx,r12
    call AvBrTrailing
    test eax,eax
    jz .err13
    xor eax,eax
.ret:
    leave
    ret
.err11:
    mov eax,11
    leave
    ret
.err13:
    mov eax,13
    leave
    ret


; AvTryAv1cSeq() -> eax 0 si sequence header extraite des configOBUs
; av1C (seq_seen=1), sinon code erreur et seq_seen=0. Ne leve pas.
AvTryAv1cSeq:
    push rbp
    mov rbp,rsp
    sub rsp,96
    cmp qword [r12+AV_AV1C_CONFIG_LEN],0
    je .err10
    mov rax,[r12+AV_AV1C_CONFIG_OFF]
    lea rax,[r13+rax]
    mov [rbp-8],rax             ; config ptr
    movzx eax,byte [rax]
    mov [rbp-16],rax            ; header
    test eax,0x81
    jnz .err10
    shr eax,3
    and eax,0xF
    cmp eax,1
    jne .err10
    mov qword [rbp-24],1        ; p
    test qword [rbp-16],4
    jz .hassize
    inc qword [rbp-24]
.hassize:
    test qword [rbp-16],2
    jz .nosize
    mov rcx,r12
    mov rdx,[rbp-8]
    add rdx,[rbp-24]
    mov r8,[r12+AV_AV1C_CONFIG_LEN]
    sub r8,[rbp-24]
    call AvBrInit
    mov rcx,r12
    call AvBrLeb128
    cmp dword [r12+AV_BR_ERR],0
    jne .err10
    mov [rbp-32],rax            ; size
    mov rax,[r12+AV_BR_BITPOS]
    shr rax,3
    add [rbp-24],rax
    jmp .sizeok
.nosize:
    mov rax,[r12+AV_AV1C_CONFIG_LEN]
    sub rax,[rbp-24]
    mov [rbp-32],rax
.sizeok:
    mov rax,[rbp-24]
    add rax,[rbp-32]
    cmp rax,[r12+AV_AV1C_CONFIG_LEN]
    ja .err10
    mov rcx,[rbp-8]
    add rcx,[rbp-24]
    mov rdx,[rbp-32]
    call AvParseSeq
    test eax,eax
    jnz .fail
    mov dword [r12+AV_SEQ_SEEN],1
    xor eax,eax
    leave
    ret
.err10:
    mov eax,10
.fail:
    mov dword [r12+AV_SEQ_SEEN],0
    leave
    ret

; AvParseObus(rcx=item ptr, rdx=item len) -> eax
AvParseObus:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx            ; item ptr
    mov [rbp-16],rdx           ; item len
    mov qword [rbp-24],0       ; pos
    mov qword [rbp-32],0       ; seen_frame_header
    mov qword [rbp-88],0       ; item_seq_seen
    ; sequence header de av1C d'abord (item sans seq ou frame avant
    ; seq) ; celle de l'item ecrase ensuite. Echec ignore ici.
    call AvTryAv1cSeq
.obuloop:
    mov edx,8192                  ; budget par OBU
    call AvBudgetCharge
    test eax,eax
    jz .err33
    mov rax,[rbp-24]
    cmp rax,[rbp-16]
    jae .after
    cmp dword [r12+AV_OBU_COUNT],1024
    jae .err9
    mov rax,[rbp-8]
    add rax,[rbp-24]
    movzx eax,byte [rax]
    mov [rbp-40],rax           ; header octet
    test eax,0x80
    jnz .err9
    test eax,1
    jnz .err9
    shr eax,3
    and eax,0xF
    mov [rbp-48],rax           ; type
    mov rax,[rbp-24]
    inc rax
    mov [rbp-56],rax           ; p
    test qword [rbp-40],4
    jz .hassize
    cmp rax,[rbp-16]
    jae .err9
    inc qword [rbp-56]
.hassize:
    test qword [rbp-40],2
    jz .nosize
    mov rcx,r12
    mov rdx,[rbp-8]
    add rdx,[rbp-56]
    mov r8,[rbp-16]
    sub r8,[rbp-56]
    call AvBrInit
    mov rcx,r12
    call AvBrLeb128
    cmp dword [r12+AV_BR_ERR],0
    jne .err9
    mov [rbp-64],rax           ; obu_size
    mov rax,[r12+AV_BR_BITPOS]
    shr rax,3
    add [rbp-56],rax
    jmp .sizeok
.nosize:
    mov rax,[rbp-16]
    sub rax,[rbp-56]
    mov [rbp-64],rax
.sizeok:
    mov rax,[rbp-56]
    add rax,[rbp-64]
    jc .err9
    cmp rax,[rbp-16]
    ja .err9
    inc dword [r12+AV_OBU_COUNT]
    mov ecx,[rbp-48]
    mov eax,1
    shl eax,cl
    or [r12+AV_OBU_MASK],eax
    cmp qword [rbp-48],1
    je .seq
    cmp qword [rbp-48],3
    je .framehdr
    cmp qword [rbp-48],6
    je .frame
    cmp qword [rbp-48],4
    je .tilegroup
    jmp .next                   ; TD/metadata/tile list/padding/reserves
.seq:
    cmp qword [rbp-88],0
    jne .next
    mov qword [rbp-88],1
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    call AvParseSeq
    test eax,eax
    jnz .ret
    mov dword [r12+AV_SEQ_SEEN],1
    jmp .next
.framehdr:
    cmp qword [rbp-32],0
    jne .next
    mov qword [rbp-32],1
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    xor r8d,r8d
    mov r9,[rbp-56]
    call AvParseFrameHdr
    test eax,eax
    jnz .ret
    mov dword [r12+AV_FRAME_SEEN],1
    jmp .next
.frame:
    cmp qword [rbp-32],0
    jne .next
    mov qword [rbp-32],1
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    mov r8d,1
    mov r9,[rbp-56]
    call AvParseFrameHdr
    test eax,eax
    jnz .ret
    mov dword [r12+AV_FRAME_SEEN],1
    jmp .next
.tilegroup:
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    mov rdx,[rbp-64]
    mov r8,[rbp-56]
    call AvParseTileGroup
    test eax,eax
    jnz .ret
.next:
    mov rax,[rbp-56]
    add rax,[rbp-64]
    mov [rbp-24],rax
    jmp .obuloop
.after:
    cmp dword [r12+AV_SEQ_SEEN],0
    je .err10
.tiles_total:
    mov eax,[r12+AV_TILE_COLS]
    imul eax,[r12+AV_TILE_ROWS]
    mov [r12+AV_TILES_TOTAL],eax
    xor eax,eax
.ret:
    leave
    ret
.err33:
    mov eax,33
    leave
    ret
.err9:
    mov eax,9
    leave
    ret
.err10:
    mov eax,10
    leave
    ret

; AvifParse(rcx=buf, rdx=len, r8=info) -> eax code (voir en-tete fichier)
AvifParse:
    push rbp
    mov rbp,rsp
    sub rsp,512
    mov [rbp-8],rbx
    mov [rbp-16],r12
    mov [rbp-24],r13
    mov [rbp-32],r14
    mov [rbp-40],r15
    mov [rbp-48],rdi
    test rcx,rcx
    jz .err1_early
    test r8,r8
    jz .err1_early
    mov r12,r8
    mov r13,rcx
    mov r14,rdx
    ; zero info
    mov rdi,r12
    xor eax,eax
    mov ecx,AV_INFO_SIZE/8
    rep stosq
    mov dword [r12+AV_SUPERRES_DENOM],8
    mov dword [r12+AV_TILE_SIZE_BYTES],1
    mov dword [r12+AV_CP],2
    mov dword [r12+AV_TC],2
    mov dword [r12+AV_MC],2
    mov dword [r12+AV_SUBSX],1
    mov dword [r12+AV_SUBSY],1
        mov dword [r12+AV_NUM_PLANES],3
    mov qword [r12+AV_BUDGET],50000000
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,10000000000
    add rax,rdx
    mov [r12+AV_DEADLINE],rax
    mov dword [r12+AV_PRIMARY_REF],7
    mov dword [r12+AV_SEQ_FORCE_SCT],2
    mov dword [r12+AV_SEQ_FORCE_IMV],2
    mov dword [r12+AV_CDEF_DAMPING],3
    cmp r14,16
    jb .err1
    ; --- boites top-level : ftyp d'abord, meta cherchee, bornes partout
    mov qword [rbp-56],0       ; pos
    mov qword [rbp-64],0       ; nombre de boites
    mov qword [rbp-72],0       ; meta ps
    mov qword [rbp-80],0       ; meta pe
    mov qword [rbp-88],0       ; ftyp ps
    mov qword [rbp-96],0       ; ftyp pe
.toploop:
    mov rax,[rbp-56]
    cmp rax,r14
    jae .topdone
    mov rax,r14
    sub rax,[rbp-56]
    cmp rax,8
    jb .topdone                 ; v27 padding final <8 octets tolere
    inc qword [rbp-64]
    cmp qword [rbp-64],4096
    ja .err3
    mov rcx,r13
    mov rdx,[rbp-56]
    mov r8,r14
    lea r9,[rbp-128]            ; box out
    call AvBoxHdr
    test eax,eax
    jnz .fail
    cmp qword [rbp-64],1
    jne .notfirst
    cmp dword [rbp-128],'ftyp'
    jne .err2
    mov rax,[rbp-56]
    add rax,[rbp-120]
    mov [rbp-88],rax
    mov rax,[rbp-112]
    mov [rbp-96],rax
.notfirst:
    cmp dword [rbp-128],'meta'
    jne .topnext
    cmp qword [rbp-72],0
    jne .topnext
    mov rax,[rbp-56]
    add rax,[rbp-120]
    mov [rbp-72],rax
    mov rax,[rbp-112]
    mov [rbp-80],rax
.topnext:
    mov rax,[rbp-112]
    mov [rbp-56],rax
    jmp .toploop
.topdone:
    cmp qword [rbp-64],0
    je .err2
    ; ftyp : brands
    mov rax,[rbp-96]
    sub rax,[rbp-88]
    cmp rax,8
    jb .err2
    test rax,3
    jnz .err2
    mov rax,[rbp-88]
    lea rax,[r13+rax]
    mov eax,[rax]
    bswap eax
    mov [r12+AV_MAJOR],eax
    mov qword [rbp-136],0      ; brand avif/avis trouve
    mov rax,[rbp-88]
    mov [rbp-144],rax          ; curseur brand
.brandloop:
    mov rax,[rbp-144]
    cmp rax,[rbp-96]
    jae .branddone
    lea rax,[r13+rax]
    cmp dword [rax],'avif'
    je .brandfound
    cmp dword [rax],'avis'
    je .brandfound
    jmp .brandnext
.brandfound:
    mov qword [rbp-136],1
.brandnext:
    mov rax,[rbp-144]
    cmp rax,[rbp-88]
    jne .brandstep
    add qword [rbp-144],8      ; major + minor
    jmp .brandloop
.brandstep:
    add qword [rbp-144],4
    jmp .brandloop
.branddone:
    cmp qword [rbp-136],0
    je .err2
    cmp qword [rbp-72],0
    je .err4
    mov rax,[rbp-80]
    sub rax,[rbp-72]
    cmp rax,4
    jb .err3
    ; --- enfants de meta : collecte (premiere occurrence de chaque type)
    mov qword [rbp-152],0      ; hdlr ps
    mov qword [rbp-160],0      ; hdlr pe
    mov qword [rbp-168],0      ; pitm ps
    mov qword [rbp-176],0      ; pitm pe
    mov qword [rbp-184],0      ; iinf ps
    mov qword [rbp-192],0      ; iinf pe
    mov qword [rbp-200],0      ; iloc ps
    mov qword [rbp-208],0      ; iloc pe
    mov qword [rbp-216],0      ; iprp ps
    mov qword [rbp-224],0      ; iprp pe
    mov qword [rbp-232],0      ; iref ps
    mov qword [rbp-240],0      ; iref pe
    mov qword [rbp-248],0      ; idat ps
    mov qword [rbp-256],0      ; idat pe
    mov rax,[rbp-72]
    lea rax,[rax+4]
    mov [rbp-56],rax
    mov qword [rbp-64],0
.mloop:
    mov rax,[rbp-56]
    cmp rax,[rbp-80]
    jae .mdone
    mov rax,[rbp-80]
    sub rax,[rbp-56]
    cmp rax,8
    jb .mdone                   ; v27 padding meta <8 octets tolere
    inc qword [rbp-64]
    cmp qword [rbp-64],4096
    ja .err3
    mov rcx,r13
    mov rdx,[rbp-56]
    mov r8,[rbp-80]
    lea r9,[rbp-128]
    call AvBoxHdr
    test eax,eax
    jnz .fail
    mov rax,[rbp-56]
    add rax,[rbp-120]
    mov [rbp-264],rax          ; payload start
    mov rax,[rbp-112]
    mov [rbp-272],rax          ; box end
    cmp dword [rbp-128],'hdlr'
    je .sethdlr
    cmp dword [rbp-128],'pitm'
    je .setpitm
    cmp dword [rbp-128],'iinf'
    je .setiinf
    cmp dword [rbp-128],'iloc'
    je .setiloc
    cmp dword [rbp-128],'iprp'
    je .setiprp
    cmp dword [rbp-128],'iref'
    je .setiref
    cmp dword [rbp-128],'idat'
    je .setidat
    jmp .mnext
.sethdlr:
    cmp qword [rbp-152],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-152],rax
    mov rax,[rbp-272]
    mov [rbp-160],rax
    jmp .mnext
.setpitm:
    cmp qword [rbp-168],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-168],rax
    mov rax,[rbp-272]
    mov [rbp-176],rax
    jmp .mnext
.setiinf:
    cmp qword [rbp-184],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-184],rax
    mov rax,[rbp-272]
    mov [rbp-192],rax
    jmp .mnext
.setiloc:
    cmp qword [rbp-200],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-200],rax
    mov rax,[rbp-272]
    mov [rbp-208],rax
    jmp .mnext
.setiprp:
    cmp qword [rbp-216],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-216],rax
    mov rax,[rbp-272]
    mov [rbp-224],rax
    jmp .mnext
.setiref:
    cmp qword [rbp-232],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-232],rax
    mov rax,[rbp-272]
    mov [rbp-240],rax
    jmp .mnext
.setidat:
    cmp qword [rbp-248],0
    jne .mnext
    mov rax,[rbp-264]
    mov [rbp-248],rax
    mov rax,[rbp-272]
    mov [rbp-256],rax
.mnext:
    mov rax,[rbp-272]
    mov [rbp-56],rax
    jmp .mloop
.mdone:
    ; hdlr
    cmp qword [rbp-152],0
    je .pitm
    mov rax,[rbp-160]
    sub rax,[rbp-152]
    cmp rax,12
    jb .pitm
    mov rax,[rbp-152]
    lea rax,[r13+rax]
    mov eax,[rax+8]
    bswap eax
    mov [r12+AV_HANDLER],eax
.pitm:
    cmp qword [rbp-168],0
    je .iinf
    mov rax,[rbp-176]
    sub rax,[rbp-168]
    cmp rax,4
    jb .err5
    mov rax,[rbp-168]
    lea rax,[r13+rax]
    movzx ecx,byte [rax]
    test ecx,ecx
    jnz .pitm32
    mov rax,[rbp-176]
    sub rax,[rbp-168]
    cmp rax,6
    jb .err5
    mov rax,[rbp-168]
    lea rax,[r13+rax]
    movzx eax,word [rax+4]
    xchg al,ah
    mov [r12+AV_PRIMARY_ID],eax
    jmp .iinf
.pitm32:
    mov rax,[rbp-176]
    sub rax,[rbp-168]
    cmp rax,8
    jb .err5
    mov rax,[rbp-168]
    lea rax,[r13+rax]
    mov eax,[rax+4]
    bswap eax
    mov [r12+AV_PRIMARY_ID],eax
.iinf:
    cmp qword [rbp-184],0
    je .iref
    mov rcx,[rbp-184]
    mov rdx,[rbp-192]
    call AvParseIinf
    test eax,eax
    jnz .fail
.iref:
    cmp qword [rbp-232],0
    je .idat
    mov rcx,[rbp-232]
    mov rdx,[rbp-240]
    call AvParseIref
    test eax,eax
    jnz .fail
.idat:
    cmp qword [rbp-248],0
    je .primary_default
    mov rax,[rbp-248]
    mov [r12+AV_IDAT_OFF],rax
    mov rax,[rbp-256]
    sub rax,[rbp-248]
    mov [r12+AV_IDAT_LEN],rax
    mov dword [r12+AV_IDAT_PRESENT],1
.primary_default:
    cmp dword [r12+AV_PRIMARY_ID],0
    jne .item_type
    ; plus petit id d'item av01
    mov qword [rbp-280],0      ; meilleur id (0 = aucun)
    mov qword [rbp-288],0      ; i
.pdloop:
    cmp qword [rbp-288],64
    jae .pddone
    mov rax,[rbp-288]
    lea rcx,[r12+AV_ITEMS]
    lea rdx,[rax*2]
    lea rcx,[rcx+rdx*8]
    cmp dword [rcx+4],'av01'
    jne .pdnext
    mov eax,[rcx]
    test eax,eax
    jz .pdnext
    cmp qword [rbp-280],0
    je .pdset
    cmp rax,[rbp-280]
    jae .pdnext
.pdset:
    mov [rbp-280],rax
.pdnext:
    inc qword [rbp-288]
    jmp .pdloop
.pddone:
    mov rax,[rbp-280]
    mov [r12+AV_PRIMARY_ID],eax
.item_type:
    cmp dword [r12+AV_PRIMARY_ID],0
    je .err5
    mov qword [rbp-288],0
.itloop:
    cmp qword [rbp-288],64
    jae .iloc
    mov rax,[rbp-288]
    lea rcx,[r12+AV_ITEMS]
    lea rdx,[rax*2]
    lea rcx,[rcx+rdx*8]
    mov eax,[r12+AV_PRIMARY_ID]
    cmp [rcx],eax
    jne .itnext
    mov eax,[rcx+4]
    bswap eax
    mov [r12+AV_ITEM_TYPE],eax
    jmp .iloc
.itnext:
    inc qword [rbp-288]
    jmp .itloop
.iloc:
    cmp qword [rbp-200],0
    je .err6
    mov rcx,[rbp-200]
    mov rdx,[rbp-208]
    call AvParseIloc
    test eax,eax
    jnz .fail
    cmp qword [rbp-216],0
    je .dims
    mov rcx,[rbp-216]
    mov rdx,[rbp-224]
    call AvParseIprp
    test eax,eax
    jnz .fail
.dims:
    mov eax,[r12+AV_ISPE_W]
    mov [r12+AV_WIDTH],eax
    mov eax,[r12+AV_ISPE_H]
    mov [r12+AV_HEIGHT],eax
    cmp dword [r12+AV_HAS_AV1C],0
    je .obus
    mov eax,[r12+AV_AV1C_DEPTH]
    mov [r12+AV_DEPTH],eax
    mov eax,[r12+AV_AV1C_CHROMA]
    mov [r12+AV_CHROMA],eax
.obus:
    mov rcx,r13
    add rcx,[r12+AV_ITEM_OFF]
    mov rdx,[r12+AV_ITEM_LEN]
    call AvParseObus
    test eax,eax
    jnz .fail
    cmp dword [r12+AV_WIDTH],0
    jne .success
    mov eax,[r12+AV_FRAME_W]
    test eax,eax
    jnz .wframe
    mov eax,[r12+AV_MAX_FRAME_W]
.wframe:
    mov [r12+AV_WIDTH],eax
    mov eax,[r12+AV_FRAME_H]
    test eax,eax
    jnz .hframe
    mov eax,[r12+AV_MAX_FRAME_H]
.hframe:
    mov [r12+AV_HEIGHT],eax
.success:
    xor eax,eax
    jmp .out
.err1_early:
    mov eax,1
    mov rbx,[rbp-8]
    mov r12,[rbp-16]
    mov r13,[rbp-24]
    mov r14,[rbp-32]
    mov r15,[rbp-40]
    mov rdi,[rbp-48]
    leave
    ret
.err1:
    mov eax,1
    jmp .out
.err2:
    mov eax,2
    jmp .out
.err3:
    mov eax,3
    jmp .out
.err4:
    mov eax,4
    jmp .out
.err5:
    mov eax,5
    jmp .out
.err6:
    mov eax,6
    jmp .out
.fail:
    ; eax = code deja
.out:
    mov [r12+AV_STATUS],eax
    mov [rbp-296],rax
    mov rbx,[rbp-8]
    mov r12,[rbp-16]
    mov r13,[rbp-24]
    mov r14,[rbp-32]
    mov r15,[rbp-40]
    mov rdi,[rbp-48]
    mov rax,[rbp-296]
    leave
    ret

; AvifParseAlpha(rcx=buf, rdx=len, r8=info primaire, r9=info alpha)
; -> eax 0 ok, 1 arguments/pas d'alpha, 6 extents alpha absents/hors
; bornes, sinon code AvParseObus (9/10/11/12/13/33). v51 chantier C.
; Remplit info alpha (8192 o, memes defauts que AvifParse) avec les
; parametres OBU de l'item alpha : item_off/len = alpha_off/len du
; primaire (extraction contigue deja verifiee par iloc, idat resolu),
; ispe alpha, configOBUs av1C alpha en repli sequence. alpha_id=0
; dans l'info alpha (pas d'alpha d'alpha). Aucun etat global.
AvifParseAlpha:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rbx
    mov [rbp-16],r12
    mov [rbp-24],r13
    mov [rbp-32],r14
    mov [rbp-40],r15
    mov [rbp-48],rdi
    mov [rbp-56],rsi
    test rcx,rcx
    jz .err1
    test r8,r8
    jz .err1
    test r9,r9
    jz .err1
    cmp dword [r8+AV_ALPHA_ID],0
    je .err1
    mov r13,rcx                 ; buf
    mov r14,rdx                 ; len
    mov r15,r8                  ; info primaire
    mov r12,r9                  ; info alpha
    cmp qword [r15+AV_ALPHA_LEN],0
    je .err6
    mov rax,[r15+AV_ALPHA_OFF]
    cmp rax,r14
    ja .err6
    mov rcx,[r15+AV_ALPHA_LEN]
    add rcx,rax
    jc .err6
    cmp rcx,r14
    ja .err6
    ; zero + defauts (miroir AvifParse)
    mov rdi,r12
    xor eax,eax
    mov ecx,AV_INFO_SIZE/8
    rep stosq
    mov dword [r12+AV_SUPERRES_DENOM],8
    mov dword [r12+AV_TILE_SIZE_BYTES],1
    mov dword [r12+AV_CP],2
    mov dword [r12+AV_TC],2
    mov dword [r12+AV_MC],2
    mov dword [r12+AV_SUBSX],1
    mov dword [r12+AV_SUBSY],1
    mov dword [r12+AV_NUM_PLANES],3
    mov qword [r12+AV_BUDGET],50000000
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,10000000000
    add rax,rdx
    mov [r12+AV_DEADLINE],rax
    mov dword [r12+AV_PRIMARY_REF],7
    mov dword [r12+AV_SEQ_FORCE_SCT],2
    mov dword [r12+AV_SEQ_FORCE_IMV],2
    mov dword [r12+AV_CDEF_DAMPING],3
    ; champs repris du primaire
    mov eax,[r15+AV_ALPHA_ID]
    mov [r12+AV_PRIMARY_ID],eax
    mov rax,[r15+AV_ALPHA_OFF]
    mov [r12+AV_ITEM_OFF],rax
    mov rax,[r15+AV_ALPHA_LEN]
    mov [r12+AV_ITEM_LEN],rax
    mov eax,[r15+AV_ALPHA_EXTENTS]
    mov [r12+AV_EXTENT_COUNT],eax
    mov eax,[r15+AV_ALPHA_ISPE_W]
    mov [r12+AV_ISPE_W],eax
    mov [r12+AV_WIDTH],eax
    mov eax,[r15+AV_ALPHA_ISPE_H]
    mov [r12+AV_ISPE_H],eax
    mov [r12+AV_HEIGHT],eax
    cmp dword [r12+AV_ISPE_W],0
    je .noispe
    mov dword [r12+AV_HAS_ISPE],1
.noispe:
    mov rax,[r15+AV_ALPHA_AV1C_OFF]
    mov [r12+AV_AV1C_CONFIG_OFF],rax
    mov rax,[r15+AV_ALPHA_AV1C_LEN]
    mov [r12+AV_AV1C_CONFIG_LEN],rax
    test rax,rax
    jz .obus
    mov dword [r12+AV_HAS_AV1C],1
.obus:
    mov rcx,r13
    add rcx,[r12+AV_ITEM_OFF]
    mov rdx,[r12+AV_ITEM_LEN]
    call AvParseObus
    test eax,eax
    jnz .out
    cmp dword [r12+AV_WIDTH],0
    jne .ok
    mov eax,[r12+AV_FRAME_W]
    test eax,eax
    jnz .wframe
    mov eax,[r12+AV_MAX_FRAME_W]
.wframe:
    mov [r12+AV_WIDTH],eax
    mov eax,[r12+AV_FRAME_H]
    test eax,eax
    jnz .hframe
    mov eax,[r12+AV_MAX_FRAME_H]
.hframe:
    mov [r12+AV_HEIGHT],eax
.ok:
    xor eax,eax
    jmp .out
.err1:
    mov eax,1
    jmp .restore
.err6:
    mov eax,6
    jmp .restore
.out:
    mov [r12+AV_STATUS],eax
.restore:
    mov rbx,[rbp-8]
    mov r12,[rbp-16]
    mov r13,[rbp-24]
    mov r14,[rbp-32]
    mov r15,[rbp-40]
    mov rdi,[rbp-48]
    mov rsi,[rbp-56]
    leave
    ret
