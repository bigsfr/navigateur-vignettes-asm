; ============================================================================
; retro_amiga.inc - decodeurs retro Amiga 100% assembleur maison, Haswell
; x86-64, aucune librairie, aucun appel Windows : fonction pure memoire
; -> BGRA, meme ABI que formats1.inc (rcx=buf, rdx=len, r8d=thumbSize
; ignore : sortie pleine resolution a info+16, r9=info ; retour 1 ok,
; 0 echec, 2 outCap insuffisant (srcW/H poses), 3 workCap insuffisant
; (workNeeded pose), 4 sans decodeur / signature non reconnue /
; variante reconnue mais non supportee). Inclure APRES decoders.inc
; (INF_*, BudgetInit/BudgetCharge). Registres preserves : rbx, rbp,
; rdi, rsi, r12-r15. Bornes strictes : toute lecture bornee par len,
; dimensions <= 64 Mpx (67108864) au total, len <= 2 Gio-1. Donnees
; tronquees = echec (jamais d'image partielle rendue), reliquat apres
; l'image ignore. Budget dur : BudgetCharge proportionnel au travail
; (pixels, chunks, paquets, ops DLTA) ; depassement = retour 0
; detail sous-code 33, contexte conserve.
;
; Detail (info+64) = 73 | contexte<<8, contexte = format :
;   0 inconnu (retour 4), 1 ILBM, 2 PBM (LBM chunky), 3 ACBM,
;   4 RGB8, 5 RGBN, 6 ANIM, 7 CDXL.
; Octet bas remplace par 16 (outCap), 17 (workCap), 33 (budget) en
; conservant le contexte, comme les autres decodeurs.
; INF_FMT : 'I' ILBM, 'L' PBM, 'C' ACBM, '8' RGB8, 'N' RGBN,
; 'M' ANIM, 'X' CDXL. INF_SCALE=1.
; work : palette 1024 o + indices W*H + alpha W*H si plan de masque
; + scratch (une scanline ILBM/PBM compressee, ou les plans complets
; pour ANIM DLTA/XOR). RGB8/RGBN : work 0 (sortie directe).
;
; IFF : FORM ILBM / "PBM " / ACBM / RGB8 / RGBN / ANIM (premiere
; frame : FORM ILBM imbrique ou chunks directs). Taille FORM
; surdeclaree toleree (bornee a len, cas reel loadscreen.ilbm),
; chunks inconnus (DPPV, CRNG, GRAB...) sautes, premier BMHD/CMAP/
; CAMG/BODY/ABIT/ANHD/DLTA retenu, ordre tolerant. CAT/LIST et
; autres FORM = retour 4 contexte 0.
; BMHD 20 o BE : w/h, nPlanes, masking 0 aucun / 1 plan de masque
; (bit 1 = opaque, 0 = transparent) / 2 couleur transparente
; (index == transparentColor => alpha 0) / 3 lasso (opaque),
; compression 0 brut / 1 ByteRun1 (autre = retour 4 ; ACBM/ABIT
; toujours brut, octet ignore). Plans 1..8 (0 = echec palette
; seule, >8 dont 24/32 deep = retour 4).
; ILBM BODY : scanlines entrelacees plan0..n-1 [+ masque], ligne de
; plan = ceil(w/16)*2 o, MSB d'abord, plan 0 = bit faible. ByteRun1
; (PackBits : 0..127 litteral n+1, -1..-127 repetition 1-n, -128
; no-op) en flux continu borne au BODY, paquets ne traversant pas
; les scanlines chez un encodeur conforme (pas de pad par scanline).
; PBM BODY : indices chunky 1 o/px, ligne w o paddee paire, ligne
; de masque chunky (non nul = opaque) si masking=1, ByteRun1 idem.
; ACBM ABIT : plans contigus entiers (plan 0 toutes lignes, ...,
; masque en dernier si masking=1), jamais compresse.
; CMAP : triplets RGB, <=256 entrees retenues, entrees manquantes =
; noir opaque, sans CMAP = rampe de gris sur l'index max. Si tous
; les octets CMAP ont le nibble bas a zero (couleurs OCS 4 bits
; justifiees a gauche, ex. F0), expansion (v>>4)*17 ; sinon octets
; 8 bits tels quels (AGA).
; CAMG : HAM 0x800 (plans 5..8 : 5/6 = HAM6 donnees 4 bits, controle
; 1 ou 2 bits ; 7/8 = HAM8 donnees 6 bits ; controle 0 palette,
; 1 modifie bleu, 2 rouge, 3 vert, retenue = pixel de gauche,
; noir en debut de ligne ; 4 bits x17, 6 bits (v<<2)|(v>>4)),
; EHB 0x80 (6 plans, index >=32 = palette[index-32] >>1 par canal).
; HAM prime si les deux bits. Sans CAMG aucun devinage HAM/EHB.
; SHAM v0 / CTBL : 16 registres RGB444 par ligne (SHAM lace : par paire).
; PCHG v1.2 non compresse, changements RGB444/888 sans alpha, debut >=0.
; DYCP seul : pas de gestion specifique ; palette CMAP
; appliquee telle quelle.
; RGB8/RGBN (TurboSilver/Imagine) : BMHD marqueurs 25/13 plans et
; compression 4 toleres sans exigence, type FORM autoritaire.
; BODY = runs : RGBN mot BE (RGB444<<4 | genlock<<3 | compte 3 bits,
; expansion x17), RGB8 long BE (RGB888<<8 | genlock<<7 | compte
; 7 bits) ; compte 0 = echappement octet, octet 0 = compte mot BE ;
; compte final 0 = echec, depassement W*H = echec, genlock ignore
; (alpha 255). Alpha toujours 255.
; ANIM premiere frame : BODY normal (ANHD absent ou operation 0),
; BODY XOR operation 1 contre frame noire (masque de plans ANHD,
; sous-rectangle w/h/x/y, placement au bit pres), ou DLTA contre
; frame noire operations 2 long / 3 short delta, 4 general
; (bits ANHD : 0 long, 1 XOR, 2 info unique, 3 RLC, 4 vertical,
; 5 offsets info longs ; listes data/info separees, offsets info
; en unites de donnees depuis le debut du plan, taille signee i16,
; RLC negatif = repetition, terminateur offset -1), 5 byte
; vertical / 6 stereo (=5 pour la 1re frame), 7 short/long
; vertical (opcodes et donnees en listes separees), 8 short/long
; vertical (opcodes+donnees entrelaces en mots/longs, derniere
; colonne mot si ligne impaire en longs). Ops verticales 5/7/8 :
; par colonne, op-count puis skip (hi bit clair non nul), uniq
; (hi bit set, compte = reste), same (0, compte, valeur) ; le bit
; XOR DPaint (bits&4, operation 5) est sans effet contre le noir.
; Operation 74 'J' (Eric Graham) et inconnues = retour 4.
; DLTA 2/3 : offset i16 >=0 = saut en unites puis 1 donnee ;
; offset <0 (hors -1 terminateur) = saut -offset-2 puis compte
; u16 puis donnees contigues. Pointeurs DLTA = offsets octets BE
; depuis le debut du chunk, 0 = plan inchange. Masque plan
; (masking=1) avec DLTA = retour 4.
; CDXL premiere frame : pas de signature, detection stricte
; (type 0..2, encodage 0 RGB / 1 HAM, arrangement 0 bit-planar /
; 1 chunky / 2 byte-planar / 4 bit-line / 6 byte-line, bit4 info
; a zero, reserves a zero, frame 0/1, taille chunk exacte =
; 32+palette+video+audio <= len) sinon retour 4 contexte 0.
; Palette : type 1 = mots 0RGB444 (x17), types 0/2 = triplets
; RGB888 ; sans palette = rampe de gris. HAM plans 5..8 comme
; ILBM. Byte-planar/byte-line : 1 octet/px/plan, bit faible =
; bit du plan (interpretation documentee, arrangements rares).
; Chunky : 1 octet index/code HAM par px, ligne w ou w paddee
; paire selon la taille exacte du chunk. Encodages 2 YUV et
; 3 AVM/DCTV reconnus mais non supportes = retour 4 contexte 7.
; Audio et frames suivantes ignores.
; ============================================================================

%define RA_BUF    -8
%define RA_LEN    -16
%define RA_INFO   -24
%define RA_W      -32
%define RA_H      -40
%define RA_CTX    -48
%define RA_FMT    -56
%define RA_WORK   -64
%define RA_CAMG   -72
%define RA_BMHD   -80
%define RA_CMAP   -88
%define RA_CMAPSZ -96
%define RA_BODY   -104
%define RA_BODYSZ -112
%define RA_ANHD   -120
%define RA_ANHDSZ -128
%define RA_DLTA   -136
%define RA_DLTASZ -144
%define RA_ABIT   -152
%define RA_ABITSZ -160
%define RA_PLANES -168
%define RA_MASKING -176
%define RA_COMP   -184
%define RA_TRANS  -192
%define RA_ROWBYTES -200
%define RA_FLAGS  -208
%define RA_X      -216
%define RA_Y      -224
%define RA_I      -232
%define RA_J      -240
%define RA_TMP    -248
%define RA_TMP2   -256
%define RA_POS    -264
%define RA_END    -272
%define RA_COUNT  -280
%define RA_HOLD   -288
%define RA_PALCNT -296
%define RA_DATABITS -304
%define RA_ANIMOP -312
%define RA_ANIMBITS -320
%define RA_PLANE  -328
%define RA_COL    -336
%define RA_BATCH  -344
%define RA_SCRATCH -352
%define RA_INDICES -360
%define RA_ALPHA  -368
%define RA_PALETTE -376
%define RA_VAL    -384
%define RA_VAL2   -392
%define RA_DESTPOS -400
%define RA_DATAPOS -408
%define RA_INFOPOS -416
%define RA_UNIT   -424
%define RA_STEP   -432
%define RA_XOR    -440
%define RA_FORMEND -448
%define RA_SCANPOS -456
%define RA_SCANEND -464
%define RA_LAYOUT -472
%define RA_ANHDMASK -480
%define RA_SUBW   -488
%define RA_SUBH   -496
%define RA_SUBX   -504
%define RA_SUBY   -512
%define RA_CDXLARR -520
%define RA_CDXLENC -528
%define RA_CDXLTYPE -536
%define RA_PALOFF -544
%define RA_PALSZ  -552
%define RA_VIDEOOFF -560
%define RA_VIDEOSZ -568
%define RA_STRIDE -576
%define RA_SRCPOS -584
%define RA_SRCEND -592
%define RA_DESTPTR -600
%define RA_OPCOUNT -608
%define RA_ROWPOS -616
%define RA_EXPBASE -624
%define RA_EXPSTRIDE -632
%define RA_CHUNKID -640
%define RA_CHUNKSZ -648
%define RA_SAVED1 -656
%define RA_SAVED2 -664
%define RA_SAVED3 -672
%define RA_SAVED4 -680
%define RA_EXPAND4 -688
%define RA_TOTALPX -696
%define RA_MASKPLANES -704
%define RA_ROWTOTAL -712
%define RA_COLWIDTH -720
%define RA_DATAEND -728
%define RA_INFOEND -736
%define RA_HASANHD -744
%define RA_LINEPAL -752
%define RA_LINEPALSZ -760
%define RA_LINEPALTYPE -768
%define RA_PCNEXT -776
%define RA_PCEND -784
%define RA_PCLINES -792
%define RA_PCCHANGES -800
%define RA_PCUNPACK -808
%define RA_PCMASK   -816
%define RA_PCOFF    -824
%define RA_PCMSIZE  -832

; Batch budget (decodeur principal uniquement) : charge %2 unites
; tous les %1 items, saute a .fail si depasse. Ecrase rax,rdx,rcx.
%macro RABATCH 2
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],%1
    jb %%skip
    mov qword [rbp+RA_BATCH],0
    mov edx,%2
    call RACharge
    test eax,eax
    jz .fail
%%skip:
%endmacro

; ---------------------------------------------------------------- dispatch
DecodeRetroAmigaNative:
    push rbp
    mov rbp,rsp
    sub rsp,832
    push rdi
    push rsi
    mov r10,rcx                   ; rep stosq ecrase rcx
    lea rdi,[rbp-832]
    xor eax,eax
    mov ecx,104
    rep stosq
    mov [rbp+RA_BUF],r10
    mov [rbp+RA_LEN],rdx
    mov [rbp+RA_INFO],r9
    test r9,r9
    jz .fail0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp+RA_INFO]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],0
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],73
    cmp qword [rbp+RA_BUF],0
    je .fail
    cmp qword [rbp+RA_LEN],2147483647
    ja .fail
    cmp qword [rbp+RA_LEN],12
    jb .unknown
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx],0x010010e3 ; classic Amiga DiskObject E310 version 1
    jne .notinfo
    mov eax,9
    mov edx,'i'
    call RASetCtx
    call RADecodeIcon
    jmp .exitcode
.notinfo:
    cmp dword [rcx],0x4D524F46    ; "FORM"
    je .iff
    jmp .cdxl
.unknown:
    mov eax,4
    jmp .exit
.unsupported:
    mov eax,4
    jmp .exit
.fail:
    xor eax,eax
    jmp .exit
.fail0:
    xor eax,eax
    pop rsi
    pop rdi
    leave
    ret
.exit:
    pop rsi
    pop rdi
    leave
    ret
.exitcode:
    jmp .exit                     ; eax = 0/2/3/4 deja pose

; ---------------------------------------------------------------- IFF
.iff:
    mov ecx,4
    call RABE32                   ; taille FORM
    cmp rax,4
    jb .fail
    add rax,8
    cmp rax,[rbp+RA_LEN]
    jbe .formendok
    mov rax,[rbp+RA_LEN]          ; surdeclaree toleree
.formendok:
    mov [rbp+RA_FORMEND],rax
    mov rcx,[rbp+RA_BUF]
    mov eax,[rcx+8]               ; type FORM
    cmp eax,'DEEP'
    jne .notdeep
    mov eax,8
    mov edx,'D'
    call RASetCtx
    call RADecodeDeep
    jmp .exitcode
.notdeep:
    cmp eax,0x4D424C49            ; ILBM
    je .t_ilbm
    cmp eax,0x204D4250            ; "PBM "
    je .t_pbm
    cmp eax,0x4D424341            ; ACBM
    je .t_acbm
    cmp eax,0x38424752            ; RGB8
    je .t_rgb8
    cmp eax,0x4E424752            ; RGBN
    je .t_rgbn
    cmp eax,0x4D494E41            ; ANIM
    je .t_anim
    jmp .unknown
.t_ilbm:
    mov eax,1
    mov edx,'I'
    jmp .setctx
.t_pbm:
    mov eax,2
    mov edx,'L'
    jmp .setctx
.t_acbm:
    mov eax,3
    mov edx,'C'
    jmp .setctx
.t_rgb8:
    mov eax,4
    mov edx,'8'
    jmp .setctx
.t_rgbn:
    mov eax,5
    mov edx,'N'
    jmp .setctx
.t_anim:
    mov eax,6
    mov edx,'M'
.setctx:
    call RASetCtx
    mov qword [rbp+RA_SCANPOS],12
    mov rax,[rbp+RA_FORMEND]
    mov [rbp+RA_SCANEND],rax
    cmp qword [rbp+RA_CTX],6
    jne .scan
    ; ANIM : FORM imbrique premiere frame ?
    cmp qword [rbp+RA_FORMEND],24
    jb .scan
    mov rcx,[rbp+RA_BUF]
    cmp dword [rcx+12],0x4D524F46
    jne .scan
    mov eax,[rcx+20]
    cmp eax,0x4D424C49
    je .nested
    cmp eax,0x204D4250
    je .nested
    cmp eax,0x4D424341
    jne .scan
.nested:
    mov ecx,16
    call RABE32                   ; taille FORM imbrique
    cmp rax,4
    jb .fail
    add rax,20                    ; 12 + 8 + taille
    cmp rax,[rbp+RA_FORMEND]
    jbe .nestedend
    mov rax,[rbp+RA_FORMEND]
.nestedend:
    mov [rbp+RA_SCANEND],rax
    mov qword [rbp+RA_SCANPOS],24
.scan:
    call RAScanChunks
    test eax,eax
    jz .fail
    cmp qword [rbp+RA_BMHD],0
    je .fail
    ; --- BMHD
    mov rcx,[rbp+RA_BMHD]
    call RABE16
    mov [rbp+RA_W],rax
    mov rcx,[rbp+RA_BMHD]
    add rcx,2
    call RABE16
    mov [rbp+RA_H],rax
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_BMHD]
    movzx eax,byte [rcx+8]
    mov [rbp+RA_PLANES],rax
    movzx eax,byte [rcx+9]
    mov [rbp+RA_MASKING],rax
    movzx eax,byte [rcx+10]
    mov [rbp+RA_COMP],rax
    mov rcx,[rbp+RA_BMHD]
    add rcx,12
    call RABE16
    mov [rbp+RA_TRANS],rax
    cmp qword [rbp+RA_W],0
    je .fail
    cmp qword [rbp+RA_H],0
    je .fail
    mov rax,[rbp+RA_W]
    imul rax,[rbp+RA_H]
    mov [rbp+RA_TOTALPX],rax
    cmp rax,67108864
    ja .fail
    mov rax,[rbp+RA_W]
    add rax,15
    shr rax,4
    shl rax,1
    mov [rbp+RA_ROWBYTES],rax
    ; --- RGB8/RGBN directs
    cmp qword [rbp+RA_CTX],4
    je .rgb
    cmp qword [rbp+RA_CTX],5
    je .rgb
    ; --- plans / masking / compression
    cmp qword [rbp+RA_PLANES],0
    je .fail
    cmp qword [rbp+RA_LINEPAL],0
    je .linevalid
    cmp qword [rbp+RA_CTX],1
    jne .unsupported
    cmp qword [rbp+RA_PLANES],8
    ja .unsupported
    cmp qword [rbp+RA_LINEPALTYPE],3
    jne .simplepal
    ; PCHG v1.2 uncompressed, 12/24-bit updates, no alpha.
    cmp qword [rbp+RA_LINEPALSZ],20
    jb .fail
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_LINEPAL]
    cmp word [rcx],0
    je .pchdr
    cmp word [rcx],0x0100
    jne .unsupported
    cmp qword [rbp+RA_LINEPALSZ],32
    jb .fail
    mov eax,[rcx+20]
    bswap eax
    cmp eax,4
    jb .fail
    cmp eax,1022
    ja .fail
    test al,1
    jnz .fail
    lea edx,[eax+28]
    mov rax,[rbp+RA_LINEPALSZ]
    sub rax,rdx
    jbe .fail
    test al,3
    jnz .fail
    cmp rax,8388608
    ja .unsupported
    mov eax,[rcx+24]
    bswap eax
    test eax,eax
    jz .fail
    cmp eax,8388608
    ja .unsupported
    mov [rbp+RA_PCUNPACK],rax
.pchdr:
    mov ax,[rcx+2]
    cmp ax,0x0100
    je .pflags
    cmp ax,0x0200
    jne .unsupported
.pflags:
    movzx eax,word [rcx+4]
    rol ax,8
    test ax,ax
    js .unsupported
    movzx edx,word [rcx+6]
    rol dx,8
    add eax,edx
    cmp rax,[rbp+RA_H]
    ja .unsupported
    lea eax,[edx+31]
    shr eax,5
    shl eax,2
    mov [rbp+RA_PCMSIZE],rax
    cmp qword [rbp+RA_PCUNPACK],0
    je .pcraw
    cmp rax,[rbp+RA_PCUNPACK]
    ja .fail
    jmp .linevalid
.pcraw:
    lea rdx,[rcx+20]
    mov [rbp+RA_PCMASK],rdx
    add eax,20
    cmp rax,[rbp+RA_LINEPALSZ]
    ja .fail
    add rax,rcx
    mov [rbp+RA_PCNEXT],rax
    add rcx,[rbp+RA_LINEPALSZ]
    mov [rbp+RA_PCEND],rcx
    jmp .linevalid
.simplepal:
    mov rax,[rbp+RA_H]
    cmp qword [rbp+RA_LINEPALTYPE],1
    jne .checkpal
    test qword [rbp+RA_CAMG],4
    jz .checkpal
    inc eax
    shr eax,1
.checkpal:
    shl rax,5
    cmp rax,[rbp+RA_LINEPALSZ]
    jne .fail
.linevalid:
    cmp qword [rbp+RA_PLANES],32
    jne .check24
    cmp qword [rbp+RA_MASKING],0 ; 32-plane RGBA only: reject additional mask
    jne .unsupported
    jmp .directrgba
.check24:
    cmp qword [rbp+RA_PLANES],24
    jne .indexedplanes
.directrgba:
    cmp qword [rbp+RA_CTX],1       ; direct-colour FORM ILBM only
    jne .unsupported
    cmp qword [rbp+RA_BODY],0
    je .fail
    cmp qword [rbp+RA_MASKING],1
    ja .unsupported
    test qword [rbp+RA_CAMG],0x880
    jnz .unsupported
    cmp qword [rbp+RA_COMP],1
    ja .unsupported
    mov rax,[rbp+RA_MASKING]
    add rax,[rbp+RA_PLANES]
    mov [rbp+RA_MASKPLANES],rax
    imul rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_ROWTOTAL],rax
    mov [rbp+RA_WORK],rax         ; one decompressed scanline including mask
    call RACheck
    cmp eax,1
    jne .exitcode
    call RADeep24
    jmp .exitcode
.indexedplanes:
    cmp qword [rbp+RA_PLANES],8
    ja .unsupported
    cmp qword [rbp+RA_MASKING],3
    ja .fail
    ; ANHD (ANIM)
    cmp qword [rbp+RA_ANHD],0
    je .noanhd
    mov qword [rbp+RA_HASANHD],1
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_ANHD]
    movzx eax,byte [rcx]
    mov [rbp+RA_ANIMOP],rax
    movzx eax,byte [rcx+1]
    mov [rbp+RA_ANHDMASK],rax
    mov rcx,[rbp+RA_ANHD]
    add rcx,2
    call RABE16
    mov [rbp+RA_SUBW],rax
    mov rcx,[rbp+RA_ANHD]
    add rcx,4
    call RABE16
    mov [rbp+RA_SUBH],rax
    mov rcx,[rbp+RA_ANHD]
    add rcx,6
    call RABE16
    movsx rax,ax
    mov [rbp+RA_SUBX],rax
    mov rcx,[rbp+RA_ANHD]
    add rcx,8
    call RABE16
    movsx rax,ax
    mov [rbp+RA_SUBY],rax
    cmp qword [rbp+RA_ANHDSZ],24
    jb .noanhd
    mov rcx,[rbp+RA_ANHD]
    add rcx,20
    call RABE32
    mov [rbp+RA_ANIMBITS],rax
.noanhd:
    ; --- mode couleur HAM/EHB
    mov qword [rbp+RA_FLAGS],0
    mov rax,[rbp+RA_CAMG]
    test rax,0x800
    jz .noham
    cmp qword [rbp+RA_PLANES],5
    jb .noham
    or qword [rbp+RA_FLAGS],1     ; HAM
    cmp qword [rbp+RA_PLANES],6
    ja .ham8
    mov qword [rbp+RA_DATABITS],4
    jmp .modeok
.ham8:
    mov qword [rbp+RA_DATABITS],6
    jmp .modeok
.noham:
    test rax,0x80
    jz .modeok
    cmp qword [rbp+RA_PLANES],6
    jne .modeok
    or qword [rbp+RA_FLAGS],2     ; EHB
.modeok:
    cmp qword [rbp+RA_MASKING],1
    jne .nomaskflag
    or qword [rbp+RA_FLAGS],4
.nomaskflag:
    mov rax,[rbp+RA_PLANES]
    cmp qword [rbp+RA_MASKING],1
    jne .maskplanesok
    inc rax
.maskplanesok:
    mov [rbp+RA_MASKPLANES],rax
    ; --- layout
    cmp qword [rbp+RA_CTX],6
    jne .notanimlayout
    cmp qword [rbp+RA_DLTA],0
    je .animbody
    cmp qword [rbp+RA_ANIMOP],2
    jb .dltaopbad
    cmp qword [rbp+RA_ANIMOP],8
    ja .unsupported               ; 'J' et inconnues
    cmp qword [rbp+RA_MASKING],1
    je .unsupported
    mov qword [rbp+RA_LAYOUT],3   ; DLTA
    jmp .layoutok
.dltaopbad:
    cmp qword [rbp+RA_HASANHD],0
    je .fail
    jmp .fail
.animbody:
    cmp qword [rbp+RA_BODY],0
    je .fail
    cmp qword [rbp+RA_HASANHD],0
    je .animnormal
    cmp qword [rbp+RA_ANIMOP],0
    je .animnormal
    cmp qword [rbp+RA_ANIMOP],1
    je .animxor
    cmp qword [rbp+RA_ANIMOP],8
    ja .unsupported
    jmp .fail                     ; op DLTA sans DLTA
.animxor:
    mov qword [rbp+RA_LAYOUT],4
    jmp .layoutok
.animnormal:
    mov qword [rbp+RA_LAYOUT],0
    jmp .layoutok
.notanimlayout:
    cmp qword [rbp+RA_CTX],2
    je .pbmlayout
    cmp qword [rbp+RA_CTX],3
    je .acbmlayout
    ; ILBM
    cmp qword [rbp+RA_BODY],0
    jne .ilbmbody
    cmp qword [rbp+RA_ABIT],0
    je .fail
    mov qword [rbp+RA_LAYOUT],1   ; ABIT tolerant dans ILBM
    jmp .layoutok
.ilbmbody:
    mov qword [rbp+RA_LAYOUT],0
    jmp .layoutok
.acbmlayout:
    cmp qword [rbp+RA_ABIT],0
    jne .acbmabit
    cmp qword [rbp+RA_BODY],0
    je .fail
    mov qword [rbp+RA_LAYOUT],0   ; BODY tolerant dans ACBM
    jmp .layoutok
.acbmabit:
    mov qword [rbp+RA_LAYOUT],1
    jmp .layoutok
.pbmlayout:
    cmp qword [rbp+RA_BODY],0
    je .fail
    mov qword [rbp+RA_LAYOUT],2
.layoutok:
    ; compression : exige 0/1 sauf ACBM contigu et DLTA
    cmp qword [rbp+RA_LAYOUT],1
    je .compok
    cmp qword [rbp+RA_LAYOUT],3
    je .compok
    cmp qword [rbp+RA_COMP],1
    ja .unsupported
.compok:
    ; --- workNeeded
    mov rax,[rbp+RA_TOTALPX]
    add rax,1024
    cmp qword [rbp+RA_MASKING],1
    jne .worknomask
    add rax,[rbp+RA_TOTALPX]
.worknomask:
    mov [rbp+RA_WORK],rax
    cmp qword [rbp+RA_LAYOUT],3
    je .workplanes
    cmp qword [rbp+RA_LAYOUT],4
    je .workplanes
    cmp qword [rbp+RA_COMP],1
    jne .workdone
    cmp qword [rbp+RA_LAYOUT],2
    je .workpbm
    cmp qword [rbp+RA_LAYOUT],0
    jne .workdone
    mov rax,[rbp+RA_MASKPLANES]
    imul rax,[rbp+RA_ROWBYTES]
    add [rbp+RA_WORK],rax
    jmp .workdone
.workpbm:
    mov rax,[rbp+RA_W]
    inc rax
    and rax,-2
    cmp qword [rbp+RA_MASKING],1
    jne .workpbm1
    shl rax,1
.workpbm1:
    add [rbp+RA_WORK],rax
    jmp .workdone
.workplanes:
    mov rax,[rbp+RA_PLANES]
    imul rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    add [rbp+RA_WORK],rax
    ; scratch scanline XOR compressee en plus
    cmp qword [rbp+RA_LAYOUT],4
    jne .workdone
    cmp qword [rbp+RA_COMP],1
    jne .workdone
    mov rax,[rbp+RA_MASKPLANES]
    imul rax,[rbp+RA_ROWBYTES]
    add rax,16
    add [rbp+RA_WORK],rax
.workdone:
    mov rax,[rbp+RA_WORK]
    mov [rbp+RA_PCOFF],rax
    mov rax,[rbp+RA_PCUNPACK]
    add [rbp+RA_WORK],rax
    add qword [rbp+RA_WORK],16
    and qword [rbp+RA_WORK],-16
    call RACheck
    cmp eax,1
    jne .exitcode
    cmp qword [rbp+RA_PCUNPACK],0
    je .pcok
    call RAExpandPchg
    test eax,eax
    jz .fail
.pcok:
    call RASetupWork
    call RAPaletteCMAP
    ; --- decode selon layout
    cmp qword [rbp+RA_LAYOUT],0
    je .dec_ilbm
    cmp qword [rbp+RA_LAYOUT],1
    je .dec_acbm
    cmp qword [rbp+RA_LAYOUT],2
    je .dec_pbm
    cmp qword [rbp+RA_LAYOUT],3
    je .dec_dlta
    cmp qword [rbp+RA_LAYOUT],4
    je .dec_xor
    jmp .fail
.dec_ilbm:
    call RADecodeILBM
    test eax,eax
    jz .fail
    jmp .convert
.dec_acbm:
    call RADecodeACBM
    test eax,eax
    jz .fail
    jmp .convert
.dec_pbm:
    call RADecodePBM
    test eax,eax
    jz .fail
    jmp .convert
.dec_dlta:
    call RADecodeDLTA
    cmp eax,1
    je .convert
    cmp eax,4
    je .unsupported
    jmp .fail
.dec_xor:
    call RADecodeXORBody
    test eax,eax
    jz .fail
.convert:
    call RATryHamE
    cmp eax,-1
    jne .exitcode
    call RAConvert
    test eax,eax
    jz .fail
    mov eax,1
    jmp .exit

; ---------------------------------------------------------------- RGB8/N
.rgb:
    cmp qword [rbp+RA_BODY],0
    je .fail
    mov qword [rbp+RA_WORK],0
    mov qword [rbp+RA_LAYOUT],5
    call RACheck
    cmp eax,1
    jne .exitcode
    call RARGBDecode
    test eax,eax
    jz .fail
    mov eax,1
    jmp .exit

; ---------------------------------------------------------------- CDXL
; Detection stricte (pas de signature) : tout ecart = retour 4 ctx 0,
; sauf encodage YUV/DCTV plausible = retour 4 ctx 7.
.cdxl:
    cmp qword [rbp+RA_LEN],32
    jb .unknown
    mov rcx,[rbp+RA_BUF]
    movzx eax,byte [rcx]          ; type
    cmp eax,2
    ja .unknown
    mov [rbp+RA_CDXLTYPE],rax
    movzx eax,byte [rcx+1]        ; info
    mov edx,eax
    and edx,0x10
    mov [rbp+RA_SAVED1],rdx       ; stereo flag
    test edx,edx
    jz .cdxlmono
    cmp qword [rbp+RA_CDXLTYPE],2  ; type 2 differs, don't guess
    je .unknown
.cdxlmono:
    mov edx,eax
    and edx,7
    mov [rbp+RA_CDXLENC],rdx
    shr eax,5
    mov [rbp+RA_CDXLARR],rax
    cmp rax,0
    je .cdxlarrok
    cmp rax,1
    je .cdxlarrok
    cmp rax,2
    je .cdxlarrok
    cmp rax,4
    je .cdxlarrok
    cmp rax,6
    je .cdxlarrok
    jmp .unknown
.cdxlarrok:
    ; reserves 10-11 et 24-31 a zero
    cmp word [rcx+10],0
    jne .unknown
    cmp qword [rcx+24],0
    je .cdxllegacy
    ; AGAConv custom extensions: type zero only, layout bit-planar.
    cmp qword [rbp+RA_CDXLTYPE],0
    jne .unknown
    cmp qword [rbp+RA_CDXLARR],0
    jne .unknown
    cmp qword [rbp+RA_CDXLENC],1
    ja .unknown
    test byte [rcx+1],8
    jnz .unknown
    cmp word [rcx+30],0
    jne .unknown
    cmp dword [rcx+6],0          ; first frame previous size
    jne .unknown
    cmp word [rcx+12],0x0100
    jne .unknown
    cmp byte [rcx+18],0
    jne .unknown
    movzx eax,byte [rcx+27]
    test eax,0x80                ; scan-doubling not certified
    jnz .unknown
    mov edx,eax
    and edx,15
    cmp edx,3
    ja .unknown
    mov qword [rbp+RA_SAVED2],1  ; custom extension present
    test eax,0x20
    setnz dl
    movzx edx,dl
    mov [rbp+RA_SAVED3],rdx      ; disable EHB flag
    test eax,0x10
    jnz .ext24
    mov qword [rbp+RA_CDXLTYPE],1 ; select existing RGB444 palette routine
.ext24:
    movzx eax,word [rcx+28]
    rol ax,8
    test eax,0x8000
    jnz .unknown
    mov edx,eax
    shr edx,12
    cmp edx,5
    ja .unknown
    mov [rbp+RA_SAVED4],rdx      ; alignment mode
    mov edx,eax
    and edx,15
    mov [rbp+RA_ANHD],rdx        ; audio padding
    mov edx,eax
    shr edx,4
    and edx,15
    mov [rbp+RA_ANHDSZ],rdx      ; video padding
    shr eax,8
    and eax,15
    mov [rbp+RA_DLTA],rax        ; palette padding
.cdxllegacy:
    mov ecx,12
    call RABE16                   ; frame
    cmp rax,1
    ja .unknown
    mov ecx,14
    call RABE16
    mov [rbp+RA_W],rax
    mov ecx,16
    call RABE16
    mov [rbp+RA_H],rax
    mov ecx,18
    call RABE16
    mov [rbp+RA_PLANES],rax
    mov ecx,20
    call RABE16
    mov [rbp+RA_PALSZ],rax
    mov ecx,22
    call RABE16
    cmp qword [rbp+RA_SAVED1],0
    je .audiosize
    shl rax,1
.audiosize:
    mov [rbp+RA_TMP],rax          ; full audio bytes
    mov ecx,2
    call RABE32
    mov [rbp+RA_TMP2],rax         ; chunk size
    cmp qword [rbp+RA_W],0
    je .unknown
    cmp qword [rbp+RA_H],0
    je .unknown
    cmp qword [rbp+RA_SAVED2],1
    jne .cdxllegacydims
    cmp qword [rbp+RA_W],128
    jb .unknown
    cmp qword [rbp+RA_H],128
    jb .unknown
    cmp qword [rbp+RA_PALSZ],0
    je .unknown
.cdxllegacydims:
    cmp qword [rbp+RA_W],8192
    ja .unknown
    cmp qword [rbp+RA_H],8192
    ja .unknown
    mov rax,[rbp+RA_W]
    imul rax,[rbp+RA_H]
    mov [rbp+RA_TOTALPX],rax
    cmp rax,67108864
    ja .unknown
    cmp qword [rbp+RA_PLANES],1
    jae .cdxlhasplanes
    cmp qword [rbp+RA_SAVED2],1
    jne .unknown
    cmp qword [rbp+RA_CDXLENC],0
    jne .unknown
.cdxlhasplanes:
    cmp qword [rbp+RA_PLANES],8
    ja .unknown
    cmp qword [rbp+RA_TMP2],32
    jb .unknown
    mov rax,[rbp+RA_TMP2]
    cmp rax,[rbp+RA_LEN]
    ja .unknown                   ; 1er chunk incomplet : non reconnu
    ; palette plausible
    cmp qword [rbp+RA_CDXLTYPE],1
    je .cdxlpal12
    mov rax,[rbp+RA_PALSZ]
    cmp rax,768
    ja .unknown
    xor edx,edx
    mov ecx,3
    div rcx
    test rdx,rdx
    jnz .unknown
    jmp .cdxlpalok
.cdxlpal12:
    cmp qword [rbp+RA_PALSZ],512
    ja .unknown
    test qword [rbp+RA_PALSZ],1
    jnz .unknown
.cdxlpalok:
    ; encodage non supporte mais plausible ?
    cmp qword [rbp+RA_CDXLENC],1
    jbe .cdxlencok
    cmp qword [rbp+RA_CDXLENC],3
    ja .unknown
    mov eax,7
    mov edx,'X'
    call RASetCtx
    jmp .unsupported
.cdxlencok:
    cmp qword [rbp+RA_CDXLENC],1
    jne .cdxlnohamcheck
    cmp qword [rbp+RA_PLANES],5
    jb .unknown
.cdxlnohamcheck:
    mov rax,[rbp+RA_W]
    add rax,15
    shr rax,4
    shl rax,1
    mov [rbp+RA_ROWBYTES],rax
    ; taille video attendue selon arrangement
    mov qword [rbp+RA_STRIDE],0
    cmp qword [rbp+RA_CDXLARR],1
    je .cdxlchunky
    cmp qword [rbp+RA_CDXLARR],2
    je .cdxlbyte
    cmp qword [rbp+RA_CDXLARR],6
    je .cdxlbyte
    mov rax,[rbp+RA_PLANES]       ; bit planar / bit line
    imul rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    jmp .cdxlvideosz
.cdxlbyte:
    mov rax,[rbp+RA_PLANES]
    imul rax,[rbp+RA_TOTALPX]
    jmp .cdxlvideosz
.cdxlchunky:
    mov rax,[rbp+RA_W]
    mov [rbp+RA_STRIDE],rax
    imul rax,[rbp+RA_H]
.cdxlvideosz:
    mov [rbp+RA_VIDEOSZ],rax
    cmp qword [rbp+RA_SAVED2],1
    jne .cdxlstdsize
    ; Validate each declared pad length against alignment when specified.
    mov ecx,[rbp+RA_SAVED4]
    test ecx,ecx
    jz .padok
    mov edx,1
    dec ecx
    shl edx,cl
    dec edx                      ; alignment minus one
    mov rcx,[rbp+RA_PALSZ]
    neg rcx
    and ecx,edx
    cmp rcx,[rbp+RA_DLTA]
    jne .unknown
    mov rcx,[rbp+RA_VIDEOSZ]
    neg rcx
    and ecx,edx
    cmp rcx,[rbp+RA_ANHDSZ]
    jne .unknown
    mov rcx,[rbp+RA_TMP]
    neg rcx
    and ecx,edx
    cmp rcx,[rbp+RA_ANHD]
    jne .unknown
.padok:
    add rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_ANHDSZ]
    add rax,[rbp+RA_ANHD]
.cdxlstdsize:
    add rax,32
    add rax,[rbp+RA_PALSZ]
    add rax,[rbp+RA_TMP]          ; + audio
    cmp rax,[rbp+RA_TMP2]
    je .cdxlsizeok
    cmp qword [rbp+RA_CDXLARR],1
    jne .unknown
    ; chunky ligne paddee paire ?
    mov rax,[rbp+RA_W]
    inc rax
    and rax,-2
    cmp rax,[rbp+RA_W]
    je .unknown
    mov [rbp+RA_STRIDE],rax
    imul rax,[rbp+RA_H]
    mov [rbp+RA_VIDEOSZ],rax
    add rax,32
    add rax,[rbp+RA_PALSZ]
    add rax,[rbp+RA_TMP]
    cmp rax,[rbp+RA_TMP2]
    jne .unknown
.cdxlsizeok:
    mov eax,7
    mov edx,'X'
    call RASetCtx
    mov qword [rbp+RA_LAYOUT],6
    mov qword [rbp+RA_MASKING],0
    mov qword [rbp+RA_FLAGS],0
    cmp qword [rbp+RA_CDXLENC],1
    je .cdxlsetham
    cmp qword [rbp+RA_SAVED2],1
    jne .cdxlnoham
    cmp qword [rbp+RA_PLANES],6
    jne .cdxlnoham
    cmp qword [rbp+RA_SAVED3],0
    jne .cdxlnoham
    ; 6-plane EHB with 32-entry palette. Do not invent missing colours.
    mov rax,96
    cmp qword [rbp+RA_CDXLTYPE],1
    je .extEhb12
    cmp qword [rbp+RA_PALSZ],192
    je .cdxlnoham              ; 24-bit AGA6 can use full palette without flag
    jmp .extEhbSize
.extEhb12:
    mov eax,64
.extEhbSize:
    cmp rax,[rbp+RA_PALSZ]
    jne .unsupported
    or qword [rbp+RA_FLAGS],2
    jmp .cdxlnoham
.cdxlsetham:
    or qword [rbp+RA_FLAGS],1
    cmp qword [rbp+RA_PLANES],6
    ja .cdxlham8
    mov qword [rbp+RA_DATABITS],4
    jmp .cdxlnoham
.cdxlham8:
    mov qword [rbp+RA_DATABITS],6
.cdxlnoham:
    mov rax,[rbp+RA_PLANES]
    mov [rbp+RA_MASKPLANES],rax
    mov qword [rbp+RA_PALOFF],32
    mov rax,[rbp+RA_PALSZ]
    add rax,32
    add rax,[rbp+RA_DLTA]
    mov [rbp+RA_VIDEOOFF],rax
    mov rax,[rbp+RA_TOTALPX]
    add rax,1024+16
    and rax,-16
    mov [rbp+RA_WORK],rax
    call RACheck
    cmp eax,1
    jne .exitcode
    call RASetupWork
    call RAPaletteCDXL
    call RADecodeCDXL
    test eax,eax
    jz .fail
    cmp qword [rbp+RA_SAVED2],1
    jne .convert
    ; AGAConv palette declared: never render an undefined index as black.
    mov rdx,[rbp+RA_TOTALPX]
    call RACharge
    test eax,eax
    jz .fail
    mov rsi,[rbp+RA_INDICES]
    mov rcx,[rbp+RA_TOTALPX]
.extindex:
    movzx eax,byte [rsi]
    inc rsi
    test qword [rbp+RA_FLAGS],1
    jz .extehb
    mov edx,[rbp+RA_DATABITS]
    mov r8d,eax
    mov r9d,ecx
    mov ecx,edx
    shr r8d,cl
    mov ecx,r9d
    test r8d,r8d
    jnz .extnext
    jmp .extcheck
.extehb:
    test qword [rbp+RA_FLAGS],2
    jz .extcheck
    and eax,31
.extcheck:
    cmp rax,[rbp+RA_PALCNT]
    jae .fail
.extnext:
    dec rcx
    jnz .extindex
    jmp .convert

; ---------------------------------------------------------------- helpers
; RACharge(edx=unites) -> eax 1/0 (detail 33 si depasse)
RACharge:
    mov rcx,[rbp+RA_INFO]
    jmp BudgetCharge

; RASetCtx(eax=contexte, edx=fmt)
RASetCtx:
    mov [rbp+RA_CTX],rax
    mov [rbp+RA_FMT],rdx
    shl rax,8
    or rax,73
    mov rcx,[rbp+RA_INFO]
    mov [rcx+INF_DETAIL],eax
    mov [rcx+INF_FMT],edx
    ret

; RACheck : src/out/scale/fmt/detail/workNeeded poses, outCap -> 2,
; workCap -> 3, budget initial -> 0, sinon 1.
RACheck:
    mov rcx,[rbp+RA_INFO]
    mov eax,[rbp+RA_W]
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp+RA_H]
    mov [rcx+INF_SRCH],eax
    mov [rcx+INF_OUTH],eax
    mov dword [rcx+INF_SCALE],1
    mov eax,[rbp+RA_FMT]
    mov [rcx+INF_FMT],eax
    mov rax,[rbp+RA_CTX]
    shl rax,8
    or rax,73
    mov [rcx+INF_DETAIL],eax
    mov rax,[rbp+RA_WORK]
    mov [rcx+INF_WORKNEED],rax
    mov rax,[rbp+RA_TOTALPX]
    shl rax,2
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    cmp qword [rcx+INF_OUTPTR],0
    je .outsmall
    mov rax,[rbp+RA_WORK]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    cmp qword [rbp+RA_WORK],0
    je .budget
    cmp qword [rcx+INF_WORKPTR],0
    je .worksmall
.budget:
    mov rdx,[rbp+RA_TOTALPX]
    shr rdx,1
    mov rax,[rbp+RA_LEN]
    shr rax,4
    add rdx,rax
    add rdx,8192
    call RACharge
    test eax,eax
    jz .fail
    mov eax,1
    ret
.outsmall:
    mov rcx,[rbp+RA_INFO]
    mov byte [rcx+INF_DETAIL],16
    mov eax,2
    ret
.worksmall:
    mov rcx,[rbp+RA_INFO]
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    ret
.fail:
    xor eax,eax
    ret

; RABE16(rcx=offset) -> rax ; RABE32 idem. Ecrase rax,rdx,r8.
RABE16:
    mov r8,[rbp+RA_BUF]
    movzx eax,byte [r8+rcx]
    shl eax,8
    movzx edx,byte [r8+rcx+1]
    or eax,edx
    ret
RABE32:
    mov r8,[rbp+RA_BUF]
    movzx eax,byte [r8+rcx]
    shl eax,8
    movzx edx,byte [r8+rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [r8+rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [r8+rcx+3]
    or eax,edx
    ret

; RAScanChunks : chunks [RA_SCANPOS,RA_SCANEND), premiers retenus.
RAScanChunks:
    mov qword [rbp+RA_BATCH],0
.loop:
    mov rax,[rbp+RA_SCANPOS]
    add rax,8
    cmp rax,[rbp+RA_SCANEND]
    ja .done
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_SCANPOS]
    mov eax,[rcx]
    mov [rbp+RA_CHUNKID],rax
    mov rcx,[rbp+RA_SCANPOS]
    add rcx,4
    call RABE32
    mov [rbp+RA_CHUNKSZ],rax
    mov rcx,[rbp+RA_SCANEND]
    sub rcx,[rbp+RA_SCANPOS]
    sub rcx,8
    cmp rax,rcx
    ja .fail                      ; chunk tronque
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],1024
    jb .nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.nobatch:
    mov rax,[rbp+RA_SCANPOS]
    add rax,8                     ; offset donnees
    mov rcx,[rbp+RA_CHUNKID]
    cmp ecx,'PCHG'
    je .pchg
    cmp ecx,'SHAM'
    je .sham
    cmp ecx,'CTBL'
    je .ctbl
    cmp ecx,0x44484D42            ; BMHD
    je .bmhd
    cmp ecx,0x50414D43            ; CMAP
    je .cmap
    cmp ecx,0x474D4143            ; CAMG
    je .camg
    cmp ecx,0x59444F42            ; BODY
    je .body
    cmp ecx,0x54494241            ; ABIT
    je .abit
    cmp ecx,0x44484E41            ; ANHD
    je .anhd
    cmp ecx,0x41544C44            ; DLTA
    je .dlta
    jmp .next
.sham:
    cmp qword [rbp+RA_CHUNKSZ],2
    jb .fail
    mov rcx,[rbp+RA_BUF]
    cmp word [rcx+rax],0
    jne .fail
    mov edx,1
    add rax,2
    mov rcx,[rbp+RA_CHUNKSZ]
    sub rcx,2
    jmp .linepal
.pchg:
    mov edx,3
    mov rcx,[rbp+RA_CHUNKSZ]
    jmp .linepal
.ctbl:
    mov edx,2
    mov rcx,[rbp+RA_CHUNKSZ]
.linepal:
    cmp qword [rbp+RA_LINEPAL],0
    jne .fail
    mov [rbp+RA_LINEPAL],rax
    mov [rbp+RA_LINEPALSZ],rcx
    mov [rbp+RA_LINEPALTYPE],rdx
    jmp .next
.bmhd:
    cmp qword [rbp+RA_BMHD],0
    jne .next
    cmp qword [rbp+RA_CHUNKSZ],20
    jb .fail
    mov [rbp+RA_BMHD],rax
    jmp .next
.cmap:
    cmp qword [rbp+RA_CMAP],0
    jne .next
    mov [rbp+RA_CMAP],rax
    mov rax,[rbp+RA_CHUNKSZ]
    mov [rbp+RA_CMAPSZ],rax
    jmp .next
.camg:
    cmp qword [rbp+RA_CHUNKSZ],4
    jb .next
    mov rcx,rax
    call RABE32
    mov [rbp+RA_CAMG],rax
    jmp .next
.body:
    cmp qword [rbp+RA_BODY],0
    jne .next
    mov [rbp+RA_BODY],rax
    mov rax,[rbp+RA_CHUNKSZ]
    mov [rbp+RA_BODYSZ],rax
    jmp .next
.abit:
    cmp qword [rbp+RA_ABIT],0
    jne .next
    mov [rbp+RA_ABIT],rax
    mov rax,[rbp+RA_CHUNKSZ]
    mov [rbp+RA_ABITSZ],rax
    jmp .next
.anhd:
    cmp qword [rbp+RA_ANHD],0
    jne .next
    cmp qword [rbp+RA_CHUNKSZ],1
    jb .next
    mov [rbp+RA_ANHD],rax
    mov rax,[rbp+RA_CHUNKSZ]
    mov [rbp+RA_ANHDSZ],rax
    jmp .next
.dlta:
    cmp qword [rbp+RA_DLTA],0
    jne .next
    mov [rbp+RA_DLTA],rax
    mov rax,[rbp+RA_CHUNKSZ]
    mov [rbp+RA_DLTASZ],rax
.next:
    mov rax,[rbp+RA_CHUNKSZ]
    add rax,8
    test qword [rbp+RA_CHUNKSZ],1
    jz .nopad
    inc rax
.nopad:
    add [rbp+RA_SCANPOS],rax
    jmp .loop
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

RASetupWork:
    mov rax,[rbp+RA_INFO]
    mov rax,[rax+INF_WORKPTR]
    mov [rbp+RA_PALETTE],rax
    add rax,1024
    mov [rbp+RA_INDICES],rax
    add rax,[rbp+RA_TOTALPX]
    mov [rbp+RA_ALPHA],rax
    cmp qword [rbp+RA_MASKING],1
    jne .scratch
    add rax,[rbp+RA_TOTALPX]
.scratch:
    mov [rbp+RA_SCRATCH],rax
    ret

; palette noire opaque puis remplissage selon source
RAPaletteClear:
    mov rdi,[rbp+RA_PALETTE]
    mov eax,0xFF000000
    mov ecx,256
    rep stosd
    ret

RAGrayPalette:
    call RAPaletteClear
    test qword [rbp+RA_FLAGS],1
    jnz .ham
    test qword [rbp+RA_FLAGS],2
    jnz .ehb
    mov ecx,[rbp+RA_PLANES]
    mov eax,1
    shl eax,cl
    dec eax
    jmp .maxok
.ham:
    mov ecx,[rbp+RA_DATABITS]
    mov eax,1
    shl eax,cl
    dec eax
    jmp .maxok
.ehb:
    mov eax,31
.maxok:
    mov [rbp+RA_TMP],rax          ; max index
    mov qword [rbp+RA_I],0
.loop:
    mov rax,[rbp+RA_I]
    cmp rax,256
    jae .done
    cmp rax,[rbp+RA_TMP]
    ja .next                      ; noir
    imul rax,255
    xor edx,edx
    div qword [rbp+RA_TMP]
    mov edx,eax
    shl edx,8
    or eax,edx
    mov edx,eax
    shl edx,8
    or eax,edx
    or eax,0xFF000000
    mov rcx,[rbp+RA_PALETTE]
    mov rdx,[rbp+RA_I]
    mov [rcx+rdx*4],eax
.next:
    inc qword [rbp+RA_I]
    jmp .loop
.done:
    ret

RAPaletteCMAP:
    cmp qword [rbp+RA_CMAP],0
    je RAGrayPalette
    mov rax,[rbp+RA_CMAPSZ]
    xor edx,edx
    mov ecx,3
    div rcx
    cmp rax,256
    jbe .cntok
    mov eax,256
.cntok:
    test rax,rax
    jz RAGrayPalette
    mov [rbp+RA_PALCNT],rax
    ; expansion 4 bits si tous nibbles bas a zero
    mov qword [rbp+RA_EXPAND4],1
    mov rax,[rbp+RA_PALCNT]
    lea rax,[rax+rax*2]
    mov [rbp+RA_COUNT],rax
    mov qword [rbp+RA_I],0
.scan:
    mov rax,[rbp+RA_I]
    cmp rax,[rbp+RA_COUNT]
    jae .scandone
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_CMAP]
    movzx eax,byte [rcx+rax]
    test eax,0x0F
    jz .scannext
    mov qword [rbp+RA_EXPAND4],0
    jmp .scandone
.scannext:
    inc qword [rbp+RA_I]
    jmp .scan
.scandone:
    call RAPaletteClear
    mov qword [rbp+RA_I],0
.loop:
    mov rax,[rbp+RA_I]
    cmp rax,[rbp+RA_PALCNT]
    jae .done
    lea rax,[rax+rax*2]
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_CMAP]
    add rcx,rax
    movzx eax,byte [rcx]          ; R
    movzx edx,byte [rcx+1]        ; G
    movzx r8d,byte [rcx+2]        ; B
    cmp qword [rbp+RA_EXPAND4],0
    je .noexp
    shr eax,4
    imul eax,17
    shr edx,4
    imul edx,17
    shr r8d,4
    imul r8d,17
.noexp:
    shl eax,16
    shl edx,8
    or eax,edx
    or eax,r8d
    or eax,0xFF000000
    mov rcx,[rbp+RA_PALETTE]
    mov rdx,[rbp+RA_I]
    mov [rcx+rdx*4],eax
    inc qword [rbp+RA_I]
    jmp .loop
.done:
    ret

RAPaletteCDXL:
    cmp qword [rbp+RA_PALSZ],0
    je RAGrayPalette
    call RAPaletteClear
    cmp qword [rbp+RA_CDXLTYPE],1
    je .pal12
    mov rax,[rbp+RA_PALSZ]
    xor edx,edx
    mov ecx,3
    div rcx
    cmp rax,256
    jbe .cnt24
    mov eax,256
.cnt24:
    mov [rbp+RA_PALCNT],rax
    mov qword [rbp+RA_I],0
.loop24:
    mov rax,[rbp+RA_I]
    cmp rax,[rbp+RA_PALCNT]
    jae .done
    lea rax,[rax+rax*2]
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_PALOFF]
    add rcx,rax
    movzx eax,byte [rcx]
    movzx edx,byte [rcx+1]
    movzx r8d,byte [rcx+2]
    shl eax,16
    shl edx,8
    or eax,edx
    or eax,r8d
    or eax,0xFF000000
    mov rcx,[rbp+RA_PALETTE]
    mov rdx,[rbp+RA_I]
    mov [rcx+rdx*4],eax
    inc qword [rbp+RA_I]
    jmp .loop24
.pal12:
    mov rax,[rbp+RA_PALSZ]
    shr rax,1
    cmp rax,256
    jbe .cnt12
    mov eax,256
.cnt12:
    mov [rbp+RA_PALCNT],rax
    mov qword [rbp+RA_I],0
.loop12:
    mov rax,[rbp+RA_I]
    cmp rax,[rbp+RA_PALCNT]
    jae .done
    mov rcx,[rbp+RA_PALOFF]
    lea rcx,[rcx+rax*2]
    call RABE16
    mov edx,eax
    shr edx,8
    and edx,0x0F
    imul edx,17                   ; R
    shl edx,16
    mov r8d,eax
    shr r8d,4
    and r8d,0x0F
    imul r8d,17                   ; G
    shl r8d,8
    or edx,r8d
    and eax,0x0F
    imul eax,17                   ; B
    or eax,edx
    or eax,0xFF000000
    mov rcx,[rbp+RA_PALETTE]
    mov rdx,[rbp+RA_I]
    mov [rcx+rdx*4],eax
    inc qword [rbp+RA_I]
    jmp .loop12
.done:
    ret

; RAExpandRow : ligne RA_Y depuis RA_EXPBASE (pointeur plan0 ligne),
; RA_EXPSTRIDE entre plans, masque = plan RA_PLANES si masking=1.
RAExpandRow:
    xor r8d,r8d                   ; x
.xloop:
    cmp r8,[rbp+RA_W]
    jae .done
    xor r10d,r10d                 ; index
    xor r9d,r9d                   ; plan
.plane:
    cmp r9,[rbp+RA_PLANES]
    jae .store
    mov rax,r9
    imul rax,[rbp+RA_EXPSTRIDE]
    add rax,[rbp+RA_EXPBASE]
    mov rcx,r8
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,r8d
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov ecx,r9d
    shl eax,cl
    or r10d,eax
    inc r9
    jmp .plane
.store:
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_W]
    add rax,r8
    mov rcx,[rbp+RA_INDICES]
    mov [rcx+rax],r10b
    cmp qword [rbp+RA_MASKING],1
    jne .nextx
    mov rdx,[rbp+RA_PLANES]
    imul rdx,[rbp+RA_EXPSTRIDE]
    add rdx,[rbp+RA_EXPBASE]
    mov rcx,r8
    shr rcx,3
    movzx edx,byte [rdx+rcx]
    mov ecx,r8d
    and ecx,7
    mov r11d,7
    sub r11d,ecx
    mov ecx,r11d
    shr edx,cl
    and edx,1
    imul edx,255
    mov rcx,[rbp+RA_ALPHA]
    mov [rcx+rax],dl
.nextx:
    inc r8
    jmp .xloop
.done:
    ret

; RADecodeBR1 : RA_DESTPTR/RA_COUNT destination, flux RA_POS..RA_END
; (offsets dans buf). Retour 1/0.
RADecodeBR1:
    mov qword [rbp+RA_BATCH],0
.loop:
    cmp qword [rbp+RA_COUNT],0
    je .done
    mov rax,[rbp+RA_POS]
    cmp rax,[rbp+RA_END]
    jae .fail
    mov rcx,[rbp+RA_BUF]
    movsx rax,byte [rcx+rax]
    inc qword [rbp+RA_POS]
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .nobatch
    mov qword [rbp+RA_BATCH],0
    push rax
    mov edx,8192
    call RACharge
    test eax,eax
    pop rax
    jz .fail
.nobatch:
    cmp rax,-128
    je .loop                      ; no-op
    test rax,rax
    js .repeat
    lea rcx,[rax+1]               ; litteral n
    cmp rcx,[rbp+RA_COUNT]
    ja .fail
    mov rax,[rbp+RA_POS]
    add rax,rcx
    cmp rax,[rbp+RA_END]
    ja .fail
    mov rsi,[rbp+RA_BUF]
    add rsi,[rbp+RA_POS]
    mov rdi,[rbp+RA_DESTPTR]
    push rcx
    rep movsb
    pop rcx
    add [rbp+RA_POS],rcx
    add [rbp+RA_DESTPTR],rcx
    sub [rbp+RA_COUNT],rcx
    jmp .loop
.repeat:
    mov rcx,1
    sub rcx,rax                   ; n = 1-ctrl
    cmp rcx,[rbp+RA_COUNT]
    ja .fail
    mov rax,[rbp+RA_POS]
    cmp rax,[rbp+RA_END]
    jae .fail
    mov rdx,[rbp+RA_BUF]
    movzx eax,byte [rdx+rax]
    inc qword [rbp+RA_POS]
    mov rdi,[rbp+RA_DESTPTR]
    push rcx
    rep stosb
    pop rcx
    add [rbp+RA_DESTPTR],rcx
    sub [rbp+RA_COUNT],rcx
    jmp .loop
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; RAConvert : indices (+alpha) -> BGRA sortie, HAM/EHB/masque/trans.
RAConvert:
    mov qword [rbp+RA_BATCH],0
    mov qword [rbp+RA_Y],0
.yloop:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    cmp qword [rbp+RA_LINEPAL],0
    je .default_hold
    cmp qword [rbp+RA_LINEPALTYPE],3
    jne .pal_simple
    call RAPchgRow
    test eax,eax
    jz .fail
    mov rdi,[rbp+RA_PALETTE]
    jmp .palhold
.pal_simple:
    cmp qword [rbp+RA_LINEPALTYPE],1
    jne .palrow
    test qword [rbp+RA_CAMG],4
    jz .palrow
    shr eax,1
.palrow:
    shl rax,5
    add rax,[rbp+RA_LINEPAL]
    add rax,[rbp+RA_BUF]
    mov rdi,[rbp+RA_PALETTE]
    xor ecx,ecx
.palcolor:
    movzx edx,word [rax+rcx*2]
    rol dx,8
    mov r8d,edx
    and edx,15
    mov r9d,r8d
    and r9d,0xf0
    shl r9d,4
    or edx,r9d
    and r8d,0xf00
    shl r8d,8
    or edx,r8d
    imul edx,17
    or edx,0xff000000
    mov [rdi+rcx*4],edx
    inc ecx
    cmp ecx,16
    jb .palcolor
.palhold:
    mov eax,[rdi]
    mov [rbp+RA_HOLD],eax
    jmp .holdok
.default_hold:
    mov dword [rbp+RA_HOLD],0xFF000000
.holdok:
    mov qword [rbp+RA_X],0
.xloop:
    mov rax,[rbp+RA_X]
    cmp rax,[rbp+RA_W]
    jae .ynext
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],8192
    jb .nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,4096
    call RACharge
    test eax,eax
    jz .fail
.nobatch:
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_W]
    add rax,[rbp+RA_X]
    mov [rbp+RA_TMP],rax          ; offset pixel
    mov rcx,[rbp+RA_INDICES]
    movzx eax,byte [rcx+rax]
    mov [rbp+RA_VAL],rax          ; index
    test qword [rbp+RA_FLAGS],1
    jnz .ham
    test qword [rbp+RA_FLAGS],2
    jnz .ehb
    mov rcx,[rbp+RA_PALETTE]
    mov eax,[rcx+rax*4]
    jmp .alpha
.ehb:
    cmp rax,32
    jb .ehbnormal
    sub rax,32
    mov rcx,[rbp+RA_PALETTE]
    mov eax,[rcx+rax*4]
    and eax,0x00FEFEFE
    shr eax,1
    jmp .alpha
.ehbnormal:
    mov rcx,[rbp+RA_PALETTE]
    mov eax,[rcx+rax*4]
    jmp .alpha
.ham:
    mov ecx,[rbp+RA_DATABITS]
    mov edx,1
    shl edx,cl
    dec edx                       ; masque donnees
    mov rax,[rbp+RA_VAL]
    and rax,rdx
    mov [rbp+RA_VAL2],rax         ; data
    mov rax,[rbp+RA_VAL]
    mov ecx,[rbp+RA_DATABITS]
    shr rax,cl                    ; controle
    test rax,rax
    jnz .hammodify
    mov rcx,[rbp+RA_PALETTE]
    mov rdx,[rbp+RA_VAL2]
    mov eax,[rcx+rdx*4]
    mov [rbp+RA_HOLD],rax
    jmp .alpha
.hammodify:
    mov [rbp+RA_TMP2],rax         ; controle 1 bleu 2 rouge 3 vert
    mov rax,[rbp+RA_VAL2]
    cmp qword [rbp+RA_DATABITS],4
    je .ham4
    mov rdx,rax
    shl rax,2
    shr rdx,4
    or rax,rdx                    ; 6 bits -> 8
    jmp .hamscaled
.ham4:
    imul rax,17
.hamscaled:
    mov rdx,[rbp+RA_HOLD]
    cmp qword [rbp+RA_TMP2],1
    je .hamblue
    cmp qword [rbp+RA_TMP2],2
    je .hamred
    and edx,0x00FF00FF             ; vert (alpha repose ci-dessous)
    shl eax,8
    or eax,edx
    or eax,0xFF000000
    jmp .hamstore
.hamblue:
    and edx,0xFFFFFF00
    or eax,edx
    jmp .hamstore
.hamred:
    and edx,0x0000FFFF
    shl eax,16
    or eax,edx
    or eax,0xFF000000
.hamstore:
    mov [rbp+RA_HOLD],rax
.alpha:
    and eax,0x00FFFFFF
    mov [rbp+RA_VAL2],rax         ; couleur sans alpha
    mov edx,255
    cmp qword [rbp+RA_MASKING],1
    je .maskalpha
    cmp qword [rbp+RA_MASKING],2
    jne .alphaset
    mov rax,[rbp+RA_VAL]
    cmp rax,[rbp+RA_TRANS]
    jne .alphaset
    xor edx,edx
    jmp .alphaset
.maskalpha:
    mov rcx,[rbp+RA_ALPHA]
    mov rax,[rbp+RA_TMP]
    movzx edx,byte [rcx+rax]
.alphaset:
    shl edx,24
    mov eax,[rbp+RA_VAL2]
    or eax,edx
    mov rcx,[rbp+RA_INFO]
    mov rcx,[rcx+INF_OUTPTR]
    mov rdx,[rbp+RA_TMP]
    mov [rcx+rdx*4],eax
    inc qword [rbp+RA_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RA_Y]
    jmp .yloop
.done:
    cmp qword [rbp+RA_LINEPALTYPE],3
    jne .success
    mov rax,[rbp+RA_PCNEXT]
    cmp rax,[rbp+RA_PCEND]
    jne .fail
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_LINEPAL]
    movzx eax,word [rcx+8]
    rol ax,8
    cmp rax,[rbp+RA_PCLINES]
    jne .fail
    mov eax,[rcx+16]
    bswap eax
    cmp rax,[rbp+RA_PCCHANGES]
    jne .fail
.success:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; ---------------------------------------------------------------- ILBM
RAPchgRow:
    mov rsi,[rbp+RA_BUF]
    add rsi,[rbp+RA_LINEPAL]
    movzx ecx,word [rsi+4]
    rol cx,8
    mov eax,[rbp+RA_Y]
    sub eax,ecx
    jb .ok
    movzx ecx,word [rsi+6]
    rol cx,8
    cmp eax,ecx
    jae .ok
    mov ecx,eax
    not ecx
    and ecx,7
    shr eax,3
    mov rdx,[rbp+RA_PCMASK]
    movzx eax,byte [rdx+rax]
    bt eax,ecx
    jnc .ok
    inc qword [rbp+RA_PCLINES]
    mov rdi,[rbp+RA_PCNEXT]
    mov rax,[rbp+RA_PCEND]
    sub rax,rdi
    cmp rax,2
    jb .fail
    sub rax,2
    movzx r8d,byte [rdi]
    movzx r9d,byte [rdi+1]
    add rdi,2
    cmp word [rsi+2],0x0200
    je .large
    mov r10d,r8d
    add r10d,r9d
    cmp r10d,32
    ja .fail
    lea ecx,[r10d*2]
    cmp rax,rcx
    jb .fail
    add [rbp+RA_PCCHANGES],r10
    xor r9d,r9d
.smallloop:
    cmp r9d,r10d
    jae .end
    movzx edx,word [rdi]
    rol dx,8
    add rdi,2
    mov r11d,edx
    shr r11d,12
    cmp r9d,r8d
    jb .lo
    add r11d,16
.lo:
    mov ecx,edx
    and edx,15
    mov eax,ecx
    and ecx,0xf0
    shl ecx,4
    or edx,ecx
    and eax,0xf00
    shl eax,8
    or edx,eax
    imul edx,17
    or edx,0xff000000
    mov rcx,[rbp+RA_PALETTE]
    mov [rcx+r11*4],edx
    inc r9d
    jmp .smallloop
.large:
    shl r8d,8
    or r8d,r9d
    cmp r8d,256
    ja .fail
    imul ecx,r8d,6
    cmp rax,rcx
    jb .fail
    add [rbp+RA_PCCHANGES],r8
.bigloop:
    test r8d,r8d
    jz .end
    movzx ecx,word [rdi]
    rol cx,8
    cmp ecx,255
    ja .fail
    movzx edx,byte [rdi+3]
    shl edx,8
    mov dl,[rdi+5]
    shl edx,8
    mov dl,[rdi+4]
    or edx,0xff000000
    mov rax,[rbp+RA_PALETTE]
    mov [rax+rcx*4],edx
    add rdi,6
    dec r8d
    jmp .bigloop
.end:
    mov [rbp+RA_PCNEXT],rdi
.ok:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

RADeep24:
    mov rax,[rbp+RA_BODY]
    mov [rbp+RA_POS],rax
    add rax,[rbp+RA_BODYSZ]
    mov [rbp+RA_END],rax
    mov qword [rbp+RA_Y],0
.row:
    mov edx,[rbp+RA_W]
    imul edx,4
    call RACharge
    test eax,eax
    jz .bad
    cmp qword [rbp+RA_COMP],0
    jne .compressed
    mov rax,[rbp+RA_POS]
    mov rcx,rax
    add rcx,[rbp+RA_ROWTOTAL]
    cmp rcx,[rbp+RA_END]
    ja .bad
    mov [rbp+RA_POS],rcx
    add rax,[rbp+RA_BUF]
    jmp .line
.compressed:
    mov rax,[rbp+RA_INFO]
    mov rax,[rax+INF_WORKPTR]
    mov [rbp+RA_DESTPTR],rax
    mov rax,[rbp+RA_MASKPLANES]
    mov [rbp+RA_I],rax
.unpack:
    mov rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_COUNT],rax
    call RADecodeBR1             ; packets may not cross a plane-row
    test eax,eax
    jz .bad
    dec qword [rbp+RA_I]
    jnz .unpack
    mov rax,[rbp+RA_INFO]
    mov rax,[rax+INF_WORKPTR]
.line:
    mov rsi,rax
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_W]
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_OUTPTR]
    lea rdi,[rdi+rax*4]
    xor r8d,r8d
.pixel:
    mov eax,r8d
    shr eax,3
    lea r9,[rsi+rax]
    mov ecx,r8d
    not ecx
    and ecx,7
    mov r10d,1
    shl r10d,cl
    xor edx,edx
    mov r11,[rbp+RA_ROWBYTES]
    mov ecx,24
.bits:
    mov al,[r9]
    test al,r10b
    setnz al
    shr edx,1
    movzx eax,al
    shl eax,23
    or edx,eax
    add r9,r11
    dec ecx
    jnz .bits
    ; low byte red, middle green, high blue -> memory BGRA
    bswap edx
    shr edx,8
    cmp qword [rbp+RA_PLANES],32
    jne .mask24
    mov ecx,8
    xor eax,eax
.abits:
    shr eax,1
    test byte [r9],r10b
    jz .acont
    or al,0x80
.acont:
    add r9,r11
    dec ecx
    jnz .abits
    shl eax,24
    or edx,eax
    jmp .store
.mask24:
    cmp qword [rbp+RA_MASKING],0
    je .opaque
    test byte [r9],r10b
    jz .store
.opaque:
    or edx,0xff000000
.store:
    mov [rdi+r8*4],edx
    inc r8d
    cmp r8,[rbp+RA_W]
    jb .pixel
    inc qword [rbp+RA_Y]
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jb .row
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

RADecodeILBM:
    mov rax,[rbp+RA_MASKPLANES]
    imul rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_ROWTOTAL],rax
    cmp qword [rbp+RA_COMP],1
    je .compressed
    imul rax,[rbp+RA_H]
    cmp rax,[rbp+RA_BODYSZ]
    ja .fail
    mov qword [rbp+RA_Y],0
.rawy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_BUF]
    add rax,[rbp+RA_BODY]
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWTOTAL]
    add rax,rcx
    mov [rbp+RA_EXPBASE],rax
    mov rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_EXPSTRIDE],rax
    call RAExpandRow
    inc qword [rbp+RA_Y]
    jmp .rawy
.compressed:
    mov rax,[rbp+RA_BODY]
    mov [rbp+RA_POS],rax
    add rax,[rbp+RA_BODYSZ]
    mov [rbp+RA_END],rax
    mov qword [rbp+RA_Y],0
.compy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_SCRATCH]
    mov [rbp+RA_DESTPTR],rax
    mov rax,[rbp+RA_ROWTOTAL]
    mov [rbp+RA_COUNT],rax
    call RADecodeBR1
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_SCRATCH]
    mov [rbp+RA_EXPBASE],rax
    mov rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_EXPSTRIDE],rax
    call RAExpandRow
    inc qword [rbp+RA_Y]
    jmp .compy
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; ---------------------------------------------------------------- ACBM
RADecodeACBM:
    mov rax,[rbp+RA_MASKPLANES]
    imul rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    cmp rax,[rbp+RA_ABITSZ]
    ja .fail
    mov rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_EXPSTRIDE],rax
    mov qword [rbp+RA_Y],0
.y:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_BUF]
    add rax,[rbp+RA_ABIT]
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWBYTES]
    add rax,rcx
    mov [rbp+RA_EXPBASE],rax
    call RAExpandRow
    inc qword [rbp+RA_Y]
    jmp .y
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; ---------------------------------------------------------------- PBM
RADecodePBM:
    mov rax,[rbp+RA_W]
    inc rax
    and rax,-2
    mov [rbp+RA_STRIDE],rax
    cmp qword [rbp+RA_MASKING],1
    jne .rowtotal
    shl rax,1
.rowtotal:
    mov [rbp+RA_ROWTOTAL],rax
    cmp qword [rbp+RA_COMP],1
    je .compressed
    imul rax,[rbp+RA_H]
    cmp rax,[rbp+RA_BODYSZ]
    ja .fail
    mov qword [rbp+RA_Y],0
.rawy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_BUF]
    add rax,[rbp+RA_BODY]
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWTOTAL]
    add rax,rcx
    mov [rbp+RA_SAVED1],rax
    call RAPBMRow
    inc qword [rbp+RA_Y]
    jmp .rawy
.compressed:
    mov rax,[rbp+RA_BODY]
    mov [rbp+RA_POS],rax
    add rax,[rbp+RA_BODYSZ]
    mov [rbp+RA_END],rax
    mov qword [rbp+RA_Y],0
.compy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_SCRATCH]
    mov [rbp+RA_DESTPTR],rax
    mov rax,[rbp+RA_ROWTOTAL]
    mov [rbp+RA_COUNT],rax
    call RADecodeBR1
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_SCRATCH]
    mov [rbp+RA_SAVED1],rax
    call RAPBMRow
    inc qword [rbp+RA_Y]
    jmp .compy
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; RAPBMRow : RA_SAVED1 = ligne chunky (+ligne masque), RA_Y
RAPBMRow:
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_W]
    mov rdi,[rbp+RA_INDICES]
    add rdi,rax
    mov rsi,[rbp+RA_SAVED1]
    mov rcx,[rbp+RA_W]
    rep movsb
    cmp qword [rbp+RA_MASKING],1
    jne .done
    xor r8d,r8d
.x:
    cmp r8,[rbp+RA_W]
    jae .done
    mov rax,[rbp+RA_SAVED1]
    add rax,[rbp+RA_STRIDE]
    movzx eax,byte [rax+r8]
    test eax,eax
    jz .zero
    mov eax,255
.zero:
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_W]
    add rcx,r8
    mov rdx,[rbp+RA_ALPHA]
    mov [rdx+rcx],al
    inc r8
    jmp .x
.done:
    ret

; ---------------------------------------------------------------- RGB8/N
RARGBDecode:
    mov rax,[rbp+RA_BODY]
    mov [rbp+RA_POS],rax
    add rax,[rbp+RA_BODYSZ]
    mov [rbp+RA_END],rax
    mov rax,[rbp+RA_TOTALPX]
    mov [rbp+RA_COUNT],rax        ; pixels restants
    mov rax,[rbp+RA_INFO]
    mov rax,[rax+INF_OUTPTR]
    mov [rbp+RA_DESTPTR],rax
.loop:
    cmp qword [rbp+RA_COUNT],0
    je .done
    cmp qword [rbp+RA_CTX],4
    je .rgb8
    ; RGBN mot BE
    mov rax,[rbp+RA_POS]
    add rax,2
    cmp rax,[rbp+RA_END]
    ja .fail
    mov rcx,[rbp+RA_POS]
    call RABE16
    add qword [rbp+RA_POS],2
    mov [rbp+RA_VAL],rax
    and rax,7
    mov [rbp+RA_VAL2],rax         ; compte
    mov rax,[rbp+RA_VAL]
    mov edx,eax
    shr edx,12
    and edx,0x0F
    imul edx,17
    shl edx,16                    ; R
    mov r8d,eax
    shr r8d,8
    and r8d,0x0F
    imul r8d,17
    shl r8d,8                     ; G
    or edx,r8d
    shr eax,4
    and eax,0x0F
    imul eax,17                   ; B
    or eax,edx
    or eax,0xFF000000
    mov [rbp+RA_TMP],rax
    jmp .count
.rgb8:
    mov rax,[rbp+RA_POS]
    add rax,4
    cmp rax,[rbp+RA_END]
    ja .fail
    mov rcx,[rbp+RA_POS]
    call RABE32
    add qword [rbp+RA_POS],4
    mov [rbp+RA_VAL],rax
    and rax,0x7F
    mov [rbp+RA_VAL2],rax
    mov rax,[rbp+RA_VAL]
    mov edx,eax
    shr edx,24
    shl edx,16                    ; R
    mov r8d,eax
    shr r8d,16
    and r8d,0xFF
    shl r8d,8                     ; G
    or edx,r8d
    shr eax,8
    and eax,0xFF                  ; B
    or eax,edx
    or eax,0xFF000000
    mov [rbp+RA_TMP],rax
.count:
    cmp qword [rbp+RA_VAL2],0
    jne .havecount
    mov rax,[rbp+RA_POS]
    cmp rax,[rbp+RA_END]
    jae .fail
    mov rcx,[rbp+RA_BUF]
    movzx eax,byte [rcx+rax]
    inc qword [rbp+RA_POS]
    mov [rbp+RA_VAL2],rax
    test rax,rax
    jnz .havecount
    mov rax,[rbp+RA_POS]
    add rax,2
    cmp rax,[rbp+RA_END]
    ja .fail
    mov rcx,[rbp+RA_POS]
    call RABE16
    add qword [rbp+RA_POS],2
    mov [rbp+RA_VAL2],rax
.havecount:
    mov rax,[rbp+RA_VAL2]
    test rax,rax
    jz .fail
    cmp rax,[rbp+RA_COUNT]
    ja .fail
    mov rdx,rax
    shr rdx,4
    add rdx,16
    push rax
    call RACharge
    test eax,eax
    pop rax
    jz .fail
    mov rdi,[rbp+RA_DESTPTR]
    mov rcx,rax
    push rax
    mov eax,[rbp+RA_TMP]
    rep stosd
    pop rax
    lea rcx,[rax*4]
    add [rbp+RA_DESTPTR],rcx
    sub [rbp+RA_COUNT],rax
    jmp .loop
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; ---------------------------------------------------------------- CDXL
RADecodeCDXL:
    cmp qword [rbp+RA_CDXLARR],1
    je .chunky
    cmp qword [rbp+RA_CDXLARR],2
    je .byteplanar
    cmp qword [rbp+RA_CDXLARR],6
    je .byteline
    ; bit planar (0) / bit line (4)
    mov qword [rbp+RA_Y],0
.bity:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_BUF]
    add rax,[rbp+RA_VIDEOOFF]
    cmp qword [rbp+RA_CDXLARR],4
    je .bitline
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWBYTES]
    add rax,rcx
    mov [rbp+RA_EXPBASE],rax
    mov rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_EXPSTRIDE],rax
    jmp .bitexpend
.bitline:
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_PLANES]
    imul rcx,[rbp+RA_ROWBYTES]
    add rax,rcx
    mov [rbp+RA_EXPBASE],rax
    mov rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_EXPSTRIDE],rax
.bitexpend:
    call RAExpandRow
    inc qword [rbp+RA_Y]
    jmp .bity
.chunky:
    mov qword [rbp+RA_Y],0
.chunkyy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rsi,[rbp+RA_BUF]
    add rsi,[rbp+RA_VIDEOOFF]
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_STRIDE]
    add rsi,rax
    mov rdi,[rbp+RA_INDICES]
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_W]
    add rdi,rax
    mov rcx,[rbp+RA_W]
    rep movsb
    inc qword [rbp+RA_Y]
    jmp .chunkyy
.byteplanar:
    mov rdi,[rbp+RA_INDICES]
    xor eax,eax
    mov rcx,[rbp+RA_TOTALPX]
    rep stosb
    mov qword [rbp+RA_PLANE],0
.bpplane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .done
    xor r8d,r8d                   ; i pixel
.bpi:
    cmp r8,[rbp+RA_TOTALPX]
    jae .bpnext
    mov rax,[rbp+RA_PLANE]
    imul rax,[rbp+RA_TOTALPX]
    add rax,r8
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_VIDEOOFF]
    movzx eax,byte [rcx+rax]
    and eax,1
    mov ecx,[rbp+RA_PLANE]
    shl eax,cl
    mov rcx,[rbp+RA_INDICES]
    or [rcx+r8],al
    inc r8
    jmp .bpi
.bpnext:
    inc qword [rbp+RA_PLANE]
    jmp .bpplane
.byteline:
    mov rdi,[rbp+RA_INDICES]
    xor eax,eax
    mov rcx,[rbp+RA_TOTALPX]
    rep stosb
    mov qword [rbp+RA_Y],0
.bly:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov qword [rbp+RA_PLANE],0
.blplane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .blnexty
    xor r8d,r8d
.blx:
    cmp r8,[rbp+RA_W]
    jae .blnextp
    mov rax,[rbp+RA_Y]
    imul rax,[rbp+RA_PLANES]
    add rax,[rbp+RA_PLANE]
    imul rax,[rbp+RA_W]
    add rax,r8
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_VIDEOOFF]
    movzx eax,byte [rcx+rax]
    and eax,1
    mov ecx,[rbp+RA_PLANE]
    shl eax,cl
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_W]
    add rcx,r8
    mov rdx,[rbp+RA_INDICES]
    or [rdx+rcx],al
    inc r8
    jmp .blx
.blnextp:
    inc qword [rbp+RA_PLANE]
    jmp .blplane
.blnexty:
    inc qword [rbp+RA_Y]
    jmp .bly
.done:
    mov eax,1
    ret

; ---------------------------------------------------------------- ANIM
; RAZeroPlanes : RA_SCRATCH = plans, RA_SAVED3 = taille d'un plan
RAZeroPlanes:
    mov rax,[rbp+RA_H]
    imul rax,[rbp+RA_ROWBYTES]
    mov [rbp+RA_SAVED3],rax
    imul rax,[rbp+RA_PLANES]
    mov rdi,[rbp+RA_SCRATCH]
    mov rcx,rax
    xor eax,eax
    rep stosb
    ret

RAPlanesExpand:
    mov qword [rbp+RA_Y],0
.y:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rax,[rbp+RA_SCRATCH]
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWBYTES]
    add rax,rcx
    mov [rbp+RA_EXPBASE],rax
    mov rax,[rbp+RA_SAVED3]
    mov [rbp+RA_EXPSTRIDE],rax
    call RAExpandRow
    inc qword [rbp+RA_Y]
    jmp .y
.done:
    ret

; RAStoreUnit : RA_PLANE, RA_DESTPOS (octet dans le plan), RA_VAL,
; RA_UNIT (2/4 ou 1), RA_XOR. Retour 1/0 bornes.
RAStoreUnit:
    mov rax,[rbp+RA_DESTPOS]
    cmp rax,[rbp+RA_SAVED3]
    jae .fail
    mov rcx,[rbp+RA_PLANE]
    imul rcx,[rbp+RA_SAVED3]
    add rcx,[rbp+RA_SCRATCH]
    add rcx,rax                   ; destination
    mov rdx,[rbp+RA_SAVED3]
    sub rdx,rax                   ; octets restants dans le plan
    cmp rdx,[rbp+RA_UNIT]
    jbe .availok
    mov rdx,[rbp+RA_UNIT]
.availok:                         ; rdx = octets a ecrire (partiel final)
    xor r8d,r8d                   ; i
.loop:
    cmp r8,rdx
    jae .done
    mov rax,[rbp+RA_UNIT]
    dec rax
    sub rax,r8
    shl rax,3                     ; decalage BE
    mov r9,[rbp+RA_VAL]
    mov r10,rcx
    mov rcx,rax
    shr r9,cl
    mov rcx,r10
    cmp qword [rbp+RA_XOR],0
    je .store
    xor [rcx+r8],r9b
    jmp .next
.store:
    mov [rcx+r8],r9b
.next:
    inc r8
    jmp .loop
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; RAReadUnit : RA_DATAPOS/RA_DATAEND offsets buf, RA_UNIT -> RA_VAL
RAReadUnit:
    mov rax,[rbp+RA_DATAPOS]
    add rax,[rbp+RA_UNIT]
    cmp rax,[rbp+RA_DATAEND]
    ja .fail
    cmp qword [rbp+RA_UNIT],1
    je .byte
    cmp qword [rbp+RA_UNIT],2
    je .word
    mov rcx,[rbp+RA_DATAPOS]
    call RABE32
    mov [rbp+RA_VAL],rax
    add qword [rbp+RA_DATAPOS],4
    jmp .done
.word:
    mov rcx,[rbp+RA_DATAPOS]
    call RABE16
    mov [rbp+RA_VAL],rax
    add qword [rbp+RA_DATAPOS],2
    jmp .done
.byte:
    mov rcx,[rbp+RA_BUF]
    add rcx,[rbp+RA_DATAPOS]
    movzx eax,byte [rcx]
    mov [rbp+RA_VAL],rax
    inc qword [rbp+RA_DATAPOS]
.done:
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; RADltaPtr(rcx=index, rdx=taille table) -> rax offset ou -1
RADltaPtr:
    mov [rbp+RA_TMP2],rdx
    lea rax,[rcx*4]
    add rax,4
    cmp rax,[rbp+RA_DLTASZ]
    ja .fail
    mov rcx,[rbp+RA_DLTA]
    lea rcx,[rcx+rax-4]
    call RABE32
    test rax,rax
    jz .done
    cmp rax,[rbp+RA_TMP2]
    jb .fail
    cmp rax,[rbp+RA_DLTASZ]
    jae .fail
.done:
    ret
.fail:
    mov rax,-1
    ret

RADecodeDLTA:
    call RAZeroPlanes
    mov qword [rbp+RA_XOR],0
    mov qword [rbp+RA_BATCH],0
    cmp qword [rbp+RA_ANIMOP],2
    je .mode23
    cmp qword [rbp+RA_ANIMOP],3
    je .mode23
    cmp qword [rbp+RA_ANIMOP],4
    je .mode4
    cmp qword [rbp+RA_ANIMOP],5
    je .mode56
    cmp qword [rbp+RA_ANIMOP],6
    je .mode56
    cmp qword [rbp+RA_ANIMOP],7
    je .mode7
    cmp qword [rbp+RA_ANIMOP],8
    je .mode8
    mov eax,4
    ret

; --- modes 2 (long) / 3 (short)
.mode23:
    cmp qword [rbp+RA_DLTASZ],32
    jb .fail
    mov qword [rbp+RA_UNIT],2
    cmp qword [rbp+RA_ANIMOP],2
    jne .m23unit
    mov qword [rbp+RA_UNIT],4
.m23unit:
    mov qword [rbp+RA_PLANE],0
.m23plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .expand
    mov rcx,rax
    mov edx,32
    call RADltaPtr
    cmp rax,-1
    je .fail
    test rax,rax
    jz .m23nextplane
    add rax,[rbp+RA_DLTA]
    mov [rbp+RA_DATAPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_DLTASZ]
    mov [rbp+RA_DATAEND],rax
    mov qword [rbp+RA_DESTPOS],0  ; en unites ici
.m23group:
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .m23nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.m23nobatch:
    mov rax,[rbp+RA_DATAPOS]
    add rax,2
    cmp rax,[rbp+RA_DATAEND]
    ja .fail
    mov rcx,[rbp+RA_DATAPOS]
    call RABE16
    add qword [rbp+RA_DATAPOS],2
    cmp rax,0xFFFF
    je .m23nextplane
    movsx rax,ax
    test rax,rax
    js .m23run
    add [rbp+RA_DESTPOS],rax
    call .m23storeone
    test eax,eax
    jz .fail
    jmp .m23group
.m23run:
    neg rax
    sub rax,2
    add [rbp+RA_DESTPOS],rax
    mov rax,[rbp+RA_DATAPOS]
    add rax,2
    cmp rax,[rbp+RA_DATAEND]
    ja .fail
    mov rcx,[rbp+RA_DATAPOS]
    call RABE16
    add qword [rbp+RA_DATAPOS],2
    mov [rbp+RA_COUNT],rax
.m23runloop:
    cmp qword [rbp+RA_COUNT],0
    je .m23group
    call .m23storeone
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m23runloop
.m23storeone:
    call RAReadUnit
    test eax,eax
    jz .m23storefail
    mov rax,[rbp+RA_DESTPOS]
    imul rax,[rbp+RA_UNIT]
    mov [rbp+RA_SAVED1],rax
    push qword [rbp+RA_DESTPOS]
    mov rax,[rbp+RA_SAVED1]
    mov [rbp+RA_DESTPOS],rax
    call RAStoreUnit
    pop qword [rbp+RA_DESTPOS]
    test eax,eax
    jz .m23storefail
    inc qword [rbp+RA_DESTPOS]
    mov eax,1
    ret
.m23storefail:
    xor eax,eax
    ret
.m23nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .m23plane

; --- mode 4 general
.mode4:
    cmp qword [rbp+RA_DLTASZ],64
    jb .fail
    mov qword [rbp+RA_UNIT],2
    test qword [rbp+RA_ANIMBITS],1
    jz .m4unit
    mov qword [rbp+RA_UNIT],4
.m4unit:
    mov rax,[rbp+RA_ANIMBITS]
    shr rax,1
    and rax,1
    mov [rbp+RA_XOR],rax
    mov qword [rbp+RA_PLANE],0
.m4plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .expand
    mov rcx,rax
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    mov [rbp+RA_SAVED1],rax       ; data ptr
    mov rcx,[rbp+RA_PLANE]
    add rcx,8
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    mov [rbp+RA_SAVED2],rax       ; info ptr
    cmp qword [rbp+RA_SAVED1],0
    je .m4nextplane               ; plan inchange
    cmp qword [rbp+RA_SAVED2],0
    je .fail
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_SAVED1]
    mov [rbp+RA_DATAPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_SAVED2]
    mov [rbp+RA_INFOPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_DLTASZ]
    mov [rbp+RA_DATAEND],rax
    mov [rbp+RA_INFOEND],rax
.m4group:
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .m4nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.m4nobatch:
    test qword [rbp+RA_ANIMBITS],32
    jnz .m4longoff
    mov rax,[rbp+RA_INFOPOS]
    add rax,2
    cmp rax,[rbp+RA_INFOEND]
    ja .fail
    mov rcx,[rbp+RA_INFOPOS]
    call RABE16
    add qword [rbp+RA_INFOPOS],2
    cmp rax,0xFFFF
    je .m4nextplane
    jmp .m4offok
.m4longoff:
    mov rax,[rbp+RA_INFOPOS]
    add rax,4
    cmp rax,[rbp+RA_INFOEND]
    ja .fail
    mov rcx,[rbp+RA_INFOPOS]
    call RABE32
    add qword [rbp+RA_INFOPOS],4
    cmp eax,0xFFFFFFFF
    je .m4nextplane
.m4offok:
    imul rax,[rbp+RA_UNIT]
    mov [rbp+RA_DESTPOS],rax      ; octet dans le plan
    mov rax,[rbp+RA_INFOPOS]
    add rax,2
    cmp rax,[rbp+RA_INFOEND]
    ja .fail
    mov rcx,[rbp+RA_INFOPOS]
    call RABE16
    add qword [rbp+RA_INFOPOS],2
    movsx rax,ax
    mov [rbp+RA_COUNT],rax        ; taille signee
    ; pas en octets
    mov rax,[rbp+RA_UNIT]
    test qword [rbp+RA_ANIMBITS],16
    jz .m4step
    mov rax,[rbp+RA_ROWBYTES]
.m4step:
    mov [rbp+RA_STEP],rax
    test qword [rbp+RA_ANIMBITS],8
    jz .m4norlc
    cmp qword [rbp+RA_COUNT],0
    jge .m4copy
    neg qword [rbp+RA_COUNT]
    call RAReadUnit
    test eax,eax
    jz .fail
.m4rlcloop:
    cmp qword [rbp+RA_COUNT],0
    je .m4group
    call RAStoreUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_STEP]
    add [rbp+RA_DESTPOS],rax
    dec qword [rbp+RA_COUNT]
    jmp .m4rlcloop
.m4norlc:
    cmp qword [rbp+RA_COUNT],0
    jl .fail
.m4copy:
    cmp qword [rbp+RA_COUNT],0
    je .m4group
    call RAReadUnit
    test eax,eax
    jz .fail
    call RAStoreUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_STEP]
    add [rbp+RA_DESTPOS],rax
    dec qword [rbp+RA_COUNT]
    jmp .m4copy
.m4nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .m4plane

; --- modes 5/6 byte vertical
.mode56:
    cmp qword [rbp+RA_DLTASZ],64
    jb .fail
    mov rax,[rbp+RA_ANIMBITS]
    shr rax,2
    and rax,1
    mov [rbp+RA_XOR],rax          ; bit DPaint (sans effet vs noir)
    mov qword [rbp+RA_UNIT],1
    mov qword [rbp+RA_PLANE],0
.m56plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .expand
    mov rcx,rax
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    test rax,rax
    jz .m56nextplane
    add rax,[rbp+RA_DLTA]
    mov [rbp+RA_DATAPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_DLTASZ]
    mov [rbp+RA_DATAEND],rax
    mov qword [rbp+RA_COL],0
.m56col:
    mov rax,[rbp+RA_COL]
    cmp rax,[rbp+RA_ROWBYTES]
    jae .m56nextplane
    call RAReadUnit               ; op-count
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    mov [rbp+RA_OPCOUNT],rax
    mov qword [rbp+RA_ROWPOS],0
.m56op:
    cmp qword [rbp+RA_OPCOUNT],0
    je .m56nextcol
    dec qword [rbp+RA_OPCOUNT]
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .m56nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.m56nobatch:
    call RAReadUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    test rax,rax
    jz .m56same
    test rax,0x80
    jnz .m56uniq
    add [rbp+RA_ROWPOS],rax       ; skip
    mov rax,[rbp+RA_ROWPOS]
    cmp rax,[rbp+RA_H]
    ja .fail
    jmp .m56op
.m56uniq:
    and rax,0x7F
    mov [rbp+RA_COUNT],rax
.m56uniqloop:
    cmp qword [rbp+RA_COUNT],0
    je .m56op
    call RAReadUnit
    test eax,eax
    jz .fail
    call .m56store
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m56uniqloop
.m56same:
    call RAReadUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    mov [rbp+RA_COUNT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
.m56sameloop:
    cmp qword [rbp+RA_COUNT],0
    je .m56op
    call .m56store
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m56sameloop
.m56store:
    mov rax,[rbp+RA_ROWPOS]
    cmp rax,[rbp+RA_H]
    jae .m56storefail
    imul rax,[rbp+RA_ROWBYTES]
    add rax,[rbp+RA_COL]
    mov [rbp+RA_DESTPOS],rax
    call RAStoreUnit
    test eax,eax
    jz .m56storefail
    inc qword [rbp+RA_ROWPOS]
    mov eax,1
    ret
.m56storefail:
    xor eax,eax
    ret
.m56nextcol:
    inc qword [rbp+RA_COL]
    jmp .m56col
.m56nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .m56plane

; --- mode 7 : opcodes octets / donnees separees short/long
.mode7:
    cmp qword [rbp+RA_DLTASZ],64
    jb .fail
    mov qword [rbp+RA_UNIT],2
    test qword [rbp+RA_ANIMBITS],1
    jz .m7unit
    mov qword [rbp+RA_UNIT],4
.m7unit:
    mov rax,[rbp+RA_UNIT]
    mov [rbp+RA_SAVED4],rax       ; unite nominale
    mov qword [rbp+RA_PLANE],0
.m7plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .expand
    mov rcx,rax
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    mov [rbp+RA_SAVED1],rax       ; opcodes
    mov rcx,[rbp+RA_PLANE]
    add rcx,8
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    mov [rbp+RA_SAVED2],rax       ; donnees
    cmp qword [rbp+RA_SAVED1],0
    je .m7nextplane
    cmp qword [rbp+RA_SAVED2],0
    je .fail
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_SAVED1]
    mov [rbp+RA_INFOPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_SAVED2]
    mov [rbp+RA_DATAPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_DLTASZ]
    mov [rbp+RA_DATAEND],rax
    mov [rbp+RA_INFOEND],rax
    mov qword [rbp+RA_COL],0
.m7col:
    mov rax,[rbp+RA_COL]
    cmp rax,[rbp+RA_ROWBYTES]
    jae .m7nextplane
    mov rax,[rbp+RA_ROWBYTES]
    sub rax,[rbp+RA_COL]
    cmp rax,[rbp+RA_SAVED4]
    jbe .m7width
    mov rax,[rbp+RA_SAVED4]
.m7width:
    mov [rbp+RA_COLWIDTH],rax
    ; op-count octet depuis liste opcodes
    mov rax,[rbp+RA_INFOPOS]
    cmp rax,[rbp+RA_INFOEND]
    jae .fail
    mov rcx,[rbp+RA_BUF]
    movzx eax,byte [rcx+rax]
    inc qword [rbp+RA_INFOPOS]
    mov [rbp+RA_OPCOUNT],rax
    mov qword [rbp+RA_ROWPOS],0
.m7op:
    cmp qword [rbp+RA_OPCOUNT],0
    je .m7nextcol
    dec qword [rbp+RA_OPCOUNT]
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .m7nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.m7nobatch:
    mov rax,[rbp+RA_INFOPOS]
    cmp rax,[rbp+RA_INFOEND]
    jae .fail
    mov rcx,[rbp+RA_BUF]
    movzx eax,byte [rcx+rax]
    inc qword [rbp+RA_INFOPOS]
    test eax,eax
    jz .m7same
    test eax,0x80
    jnz .m7uniq
    add [rbp+RA_ROWPOS],rax
    mov rax,[rbp+RA_ROWPOS]
    cmp rax,[rbp+RA_H]
    ja .fail
    jmp .m7op
.m7uniq:
    and eax,0x7F
    mov [rbp+RA_COUNT],rax
.m7uniqloop:
    cmp qword [rbp+RA_COUNT],0
    je .m7op
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
    call .m7store
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m7uniqloop
.m7same:
    mov rax,[rbp+RA_INFOPOS]
    cmp rax,[rbp+RA_INFOEND]
    jae .fail
    mov rcx,[rbp+RA_BUF]
    movzx eax,byte [rcx+rax]
    inc qword [rbp+RA_INFOPOS]
    mov [rbp+RA_COUNT],rax
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
.m7sameloop:
    cmp qword [rbp+RA_COUNT],0
    je .m7op
    call .m7store
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m7sameloop
.m7store:
    mov rax,[rbp+RA_ROWPOS]
    cmp rax,[rbp+RA_H]
    jae .m7storefail
    imul rax,[rbp+RA_ROWBYTES]
    add rax,[rbp+RA_COL]
    mov [rbp+RA_DESTPOS],rax
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAStoreUnit
    test eax,eax
    jz .m7storefail
    inc qword [rbp+RA_ROWPOS]
    mov eax,1
    ret
.m7storefail:
    xor eax,eax
    ret
.m7nextcol:
    mov rax,[rbp+RA_COLWIDTH]
    add [rbp+RA_COL],rax
    jmp .m7col
.m7nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .m7plane

; --- mode 8 : opcodes+donnees entrelaces short/long
.mode8:
    cmp qword [rbp+RA_DLTASZ],64
    jb .fail
    mov qword [rbp+RA_SAVED4],2
    test qword [rbp+RA_ANIMBITS],1
    jz .m8unit
    mov qword [rbp+RA_SAVED4],4
.m8unit:
    mov qword [rbp+RA_PLANE],0
.m8plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .expand
    mov rcx,rax
    mov edx,64
    call RADltaPtr
    cmp rax,-1
    je .fail
    test rax,rax
    jz .m8nextplane
    add rax,[rbp+RA_DLTA]
    mov [rbp+RA_DATAPOS],rax
    mov rax,[rbp+RA_DLTA]
    add rax,[rbp+RA_DLTASZ]
    mov [rbp+RA_DATAEND],rax
    mov qword [rbp+RA_COL],0
.m8col:
    mov rax,[rbp+RA_COL]
    cmp rax,[rbp+RA_ROWBYTES]
    jae .m8nextplane
    mov rax,[rbp+RA_ROWBYTES]
    sub rax,[rbp+RA_COL]
    cmp rax,[rbp+RA_SAVED4]
    jbe .m8width
    mov rax,[rbp+RA_SAVED4]
.m8width:
    mov [rbp+RA_COLWIDTH],rax
    mov [rbp+RA_UNIT],rax
    call RAReadUnit               ; op-count en mot/long
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    mov [rbp+RA_OPCOUNT],rax
    mov qword [rbp+RA_ROWPOS],0
.m8op:
    cmp qword [rbp+RA_OPCOUNT],0
    je .m8nextcol
    dec qword [rbp+RA_OPCOUNT]
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],4096
    jb .m8nobatch
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.m8nobatch:
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    test rax,rax
    jz .m8same
    cmp qword [rbp+RA_COLWIDTH],2
    je .m8test16
    test eax,0x80000000
    jnz .m8uniq
    jmp .m8skip
.m8test16:
    test eax,0x8000
    jnz .m8uniq
.m8skip:
    add [rbp+RA_ROWPOS],rax
    mov rax,[rbp+RA_ROWPOS]
    cmp rax,[rbp+RA_H]
    ja .fail
    jmp .m8op
.m8uniq:
    cmp qword [rbp+RA_COLWIDTH],2
    je .m8uniq16
    and eax,0x7FFFFFFF
    jmp .m8uniqcnt
.m8uniq16:
    and eax,0x7FFF
.m8uniqcnt:
    mov [rbp+RA_COUNT],rax
.m8uniqloop:
    cmp qword [rbp+RA_COUNT],0
    je .m8op
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
    call .m7store                 ; meme stockage colonne
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m8uniqloop
.m8same:
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
    mov rax,[rbp+RA_VAL]
    mov [rbp+RA_COUNT],rax
    mov rax,[rbp+RA_COLWIDTH]
    mov [rbp+RA_UNIT],rax
    call RAReadUnit
    test eax,eax
    jz .fail
.m8sameloop:
    cmp qword [rbp+RA_COUNT],0
    je .m8op
    call .m7store
    test eax,eax
    jz .fail
    dec qword [rbp+RA_COUNT]
    jmp .m8sameloop
.m8nextcol:
    mov rax,[rbp+RA_COLWIDTH]
    add [rbp+RA_COL],rax
    jmp .m8col
.m8nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .m8plane

.expand:
    call RAPlanesExpand
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; ---------------------------------------------------------------- XOR BODY
RADecodeXORBody:
    call RAZeroPlanes
    cmp qword [rbp+RA_MASKING],1
    jne .noalpha
    mov rdi,[rbp+RA_ALPHA]
    xor eax,eax
    mov rcx,[rbp+RA_TOTALPX]
    rep stosb
.noalpha:
    ; sous-rectangle par defaut plein cadre
    cmp qword [rbp+RA_SUBW],0
    jne .subok
    mov rax,[rbp+RA_W]
    mov [rbp+RA_SUBW],rax
    mov rax,[rbp+RA_H]
    mov [rbp+RA_SUBH],rax
    mov qword [rbp+RA_SUBX],0
    mov qword [rbp+RA_SUBY],0
.subok:
    cmp qword [rbp+RA_SUBH],0
    je .fail
    cmp qword [rbp+RA_SUBX],0
    jl .fail
    cmp qword [rbp+RA_SUBY],0
    jl .fail
    mov rax,[rbp+RA_SUBX]
    add rax,[rbp+RA_SUBW]
    cmp rax,[rbp+RA_W]
    ja .fail
    mov rax,[rbp+RA_SUBY]
    add rax,[rbp+RA_SUBH]
    cmp rax,[rbp+RA_H]
    ja .fail
    ; masque de plans present
    cmp qword [rbp+RA_ANHDMASK],0
    jne .maskok
    mov ecx,[rbp+RA_PLANES]
    mov eax,1
    shl eax,cl
    dec eax
    mov [rbp+RA_ANHDMASK],rax
.maskok:
    mov rax,[rbp+RA_SUBW]
    add rax,15
    shr rax,4
    shl rax,1
    mov [rbp+RA_STRIDE],rax       ; rowBytes sous-rect
    ; compte plans presents
    mov qword [rbp+RA_COUNT],0
    mov qword [rbp+RA_PLANE],0
.countplanes:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .counted
    mov ecx,[rbp+RA_PLANE]
    mov rax,[rbp+RA_ANHDMASK]
    shr rax,cl
    and rax,1
    add [rbp+RA_COUNT],rax
    inc qword [rbp+RA_PLANE]
    jmp .countplanes
.counted:
    mov rax,[rbp+RA_COUNT]
    cmp qword [rbp+RA_MASKING],1
    jne .rowtotal
    inc rax
.rowtotal:
    imul rax,[rbp+RA_STRIDE]
    mov [rbp+RA_ROWTOTAL],rax
    cmp qword [rbp+RA_COMP],1
    je .compressed
    imul rax,[rbp+RA_SUBH]
    cmp rax,[rbp+RA_BODYSZ]
    ja .fail
    mov qword [rbp+RA_Y],0
.rawy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_SUBH]
    jae .expand
    mov rax,[rbp+RA_BUF]
    add rax,[rbp+RA_BODY]
    mov rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWTOTAL]
    add rax,rcx
    mov [rbp+RA_SAVED1],rax
    call RAXORRow
    inc qword [rbp+RA_Y]
    jmp .rawy
.compressed:
    mov rax,[rbp+RA_BODY]
    mov [rbp+RA_POS],rax
    add rax,[rbp+RA_BODYSZ]
    mov [rbp+RA_END],rax
    mov qword [rbp+RA_Y],0
.compy:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_SUBH]
    jae .expand
    mov rax,[rbp+RA_SCRATCH]
    mov rcx,[rbp+RA_PLANES]
    imul rcx,[rbp+RA_SAVED3]
    add rax,rcx                   ; scratch apres les plans
    mov [rbp+RA_SAVED1],rax
    mov [rbp+RA_DESTPTR],rax
    mov rax,[rbp+RA_ROWTOTAL]
    mov [rbp+RA_COUNT],rax
    call RADecodeBR1
    test eax,eax
    jz .fail
    call RAXORRow
    inc qword [rbp+RA_Y]
    jmp .compy
.expand:
    mov rax,[rbp+RA_MASKING]
    push rax
    mov qword [rbp+RA_MASKING],0  ; alpha deja posee si masque
    call RAPlanesExpand
    pop rax
    mov [rbp+RA_MASKING],rax
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; RAXORRow : RA_SAVED1 scanline sous-rect, RA_Y ligne relative
RAXORRow:
    mov qword [rbp+RA_SAVED2],0   ; index ligne presente
    mov qword [rbp+RA_PLANE],0
.plane:
    mov rax,[rbp+RA_PLANE]
    cmp rax,[rbp+RA_PLANES]
    jae .maskrow
    mov ecx,[rbp+RA_PLANE]
    mov rax,[rbp+RA_ANHDMASK]
    shr rax,cl
    and rax,1
    jz .nextplane
    mov qword [rbp+RA_X],0
.x:
    mov rax,[rbp+RA_X]
    cmp rax,[rbp+RA_SUBW]
    jae .nextpresent
    ; bit source
    mov rax,[rbp+RA_SAVED2]
    imul rax,[rbp+RA_STRIDE]
    add rax,[rbp+RA_SAVED1]
    mov rcx,[rbp+RA_X]
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,[rbp+RA_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov [rbp+RA_VAL],rax
    ; destination plan
    mov rax,[rbp+RA_PLANE]
    imul rax,[rbp+RA_SAVED3]
    add rax,[rbp+RA_SCRATCH]
    mov rcx,[rbp+RA_SUBY]
    add rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_ROWBYTES]
    add rax,rcx
    mov rcx,[rbp+RA_SUBX]
    add rcx,[rbp+RA_X]
    mov rdx,rcx
    shr rcx,3
    add rax,rcx                   ; octet destination
    and edx,7
    mov ecx,7
    sub ecx,edx                   ; position bit
    mov edx,1
    shl edx,cl
    cmp qword [rbp+RA_VAL],0
    je .clearbit
    or [rax],dl
    jmp .nextx
.clearbit:
    not edx
    and [rax],dl
.nextx:
    inc qword [rbp+RA_X]
    jmp .x
.nextpresent:
    inc qword [rbp+RA_SAVED2]
.nextplane:
    inc qword [rbp+RA_PLANE]
    jmp .plane
.maskrow:
    cmp qword [rbp+RA_MASKING],1
    jne .done
    mov qword [rbp+RA_X],0
.mx:
    mov rax,[rbp+RA_X]
    cmp rax,[rbp+RA_SUBW]
    jae .done
    mov rax,[rbp+RA_SAVED2]
    imul rax,[rbp+RA_STRIDE]
    add rax,[rbp+RA_SAVED1]
    mov rcx,[rbp+RA_X]
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,[rbp+RA_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    imul eax,255
    mov rcx,[rbp+RA_SUBY]
    add rcx,[rbp+RA_Y]
    imul rcx,[rbp+RA_W]
    add rcx,[rbp+RA_SUBX]
    add rcx,[rbp+RA_X]
    mov rdx,[rbp+RA_ALPHA]
    mov [rdx+rcx],al
    inc qword [rbp+RA_X]
    jmp .mx
.done:
    ret

; PCHG v1.2: bounded static tree, BE signed word offsets, MSB first.
RAExpandPchg:
    mov rsi,[rbp+RA_BUF]
    add rsi,[rbp+RA_LINEPAL]
    mov rdx,[rbp+RA_LINEPALSZ]
    shl rdx,3
    add rdx,[rbp+RA_PCUNPACK]
    call RACharge
    test eax,eax
    jz .bad
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_WORKPTR]
    add rdi,[rbp+RA_PCOFF]
    mov [rbp+RA_PCMASK],rdi
    mov rax,[rbp+RA_PCMSIZE]
    add rax,rdi
    mov [rbp+RA_PCNEXT],rax
    mov rax,[rbp+RA_PCUNPACK]
    add rax,rdi
    mov [rbp+RA_PCEND],rax
    mov eax,[rsi+20]
    bswap eax
    mov r11,[rbp+RA_LINEPALSZ]
    add r11,rsi
    lea r8,[rsi+28]               ; tree start
    lea rsi,[r8+rax]              ; next input byte
    lea r9,[rsi-2]                ; root
    mov r10,r9
    xor ecx,ecx
.bit:
    test ecx,ecx
    jnz .have
    cmp rsi,r11
    jae .bad
    movzx edx,byte [rsi]
    inc rsi
    mov ecx,8
.have:
    dec ecx
    add dl,dl
    jc .right
    sub r10,2
    cmp r10,r8
    jb .bad
    movzx eax,word [r10]
    rol ax,8
    cmp eax,0x100
    jb .bit
    cmp eax,0x1ff
    jbe .leaf
    test ax,ax
    js .bit
    jmp .bad
.right:
    movzx eax,word [r10]
    rol ax,8
    test ax,ax
    jns .rightleaf
    test al,1
    jnz .bad
    movsx rax,ax
    add r10,rax
    cmp r10,r8
    jb .bad
    jmp .bit
.rightleaf:
    cmp eax,255
    ja .bad
.leaf:
    mov [rdi],al
    inc rdi
    mov r10,r9
    cmp rdi,[rbp+RA_PCEND]
    jb .bit
    sub r11,rsi
    cmp r11,4
    jae .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

%include "amiga_deep.inc"

%include "amiga_icon.inc"

%include "amiga_hame.inc"
