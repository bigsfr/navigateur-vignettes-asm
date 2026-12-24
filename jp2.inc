; ============================================================================
; jp2.inc - decodeur JPEG2000 JP2/J2K 100% assembleur maison, Haswell
; x86-64, aucune librairie, aucun appel Windows : fonction pure memoire
; -> BGRA. Meme ABI que decoders.inc/formats1.inc :
;   DecodeJp2Native(rcx=buf, rdx=len, r8d=thumbSize, r9=info) -> eax
;   1 ok (BGRA outW*outH*4 dans INF_OUTPTR, INF_OUTW/H, INF_SRCW/H,
;     INF_SCALE = denominateur de reduction 2^d, INF_FMT='2')
;   0 echec (detail pose), 2 outCap insuffisant (outW/H poses),
;   3 workCap insuffisant (INF_WORKNEED pose, croissant a chaque
;     relance), 4 variante non supportee (placeholder raison 7).
; Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge).
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15.
; detail = 70 | etape<<8 ; etapes : 1 boxes JP2, 2 SIZ, 3 COD/QCD/
; COC/QCC, 4 SOT/tuile, 5 tier-2 paquets, 6 MQ/EBCOT, 7 DWT,
; 8 MCT/couleur, 9 variante non supportee (retour 4). Budget depasse :
; BudgetCharge ecrase l'octet bas en 33 (contexte conserve).
; thumbSize : 0 = pleine resolution ; sinon reduction par puissances
; de 2 la plus faible donnant max(outW,outH) <= thumbSize. La part
; decodee est bornee par NL min des composants : seuls les codeblocks
; des resolutions <= NL-d sont decodes EBCOT, les corps des paquets
; superieurs sont sautes apres lecture de leur en-tete tier-2. Si NL
; est insuffisant (ex. NL=0), le reste de la reduction est fait par
; echantillonnage des plans a la conversion BGRA.
; Couverture : boites JP2 (signature, ftyp, jp2h/ihdr/colr/cdef,
; jp2c, boites 64 bits et longueur 0) et codestream brut FF4F ;
; SOC SIZ COD COC QCD QCC POC COM TLM PLM/PLT (sautes), PPM/PPT
; (en-tetes de paquets empaquetes, alignes octet par paquet),
; tuiles/parties multiples, progressions LRCP RLCP RPCL PCRL CPRL,
; precincts, SOP/EPH, couches multiples, DWT 5/3 et 9/7, EBCOT
; tier-1 complet (MQ, SPP/MRP/CUP, run-length, styles bypass, reset,
; termination, vertically causal, predictable termination ignoree,
; segmentation symbols), tier-2 tag trees inclusion/zero-bitplanes,
; MCT RCT/ICT, quantification styles 0/1/2, composants 1..4,
; profondeur 1..16 signee ou non (echelle vers 8 bits),
; sous-echantillonnage composant par replication, colr sRGB/gris/
; sYCC (ICC accepte et ignore, traite sRGB/gris).
; Refus propre (retour 4) : signature inconnue, palette pclr/cmap,
; RGN, plus de 4 composants, profondeur > 16, cdef incomprehensible,
; POC > 32 segments, style de quantification > 2, transformee > 1,
; progression > 4, bits de style codeblock inconnus.
; Prouve par tests/jp2 (corpus 94, echantillons, extra, fuzz) ;
; styles bypass/reset/termall/vertically causal implementes mais
; non couverts par un encodeur disponible ici (segmentation symbols
; prouvee par sample1). Voir tests/jp2/README-tests.md.
; Bornes strictes : len <= 2 Gio-1, dimensions <= 2^24 par axe et
; <= 64 Mpx, composants 1..4, profondeur 1..16 (echelle vers 8 bits),
; NL <= 32, couches <= 65535, tuiles/paquets/codeblocks bornes par
; la taille du fichier et le budget. Toute lecture bornee par len,
; toute ecriture bornee par outCap/workCap verifies avant usage.
; Travail (work) : etat+parametres, table des tuiles, liste des
; parties de tuile, parametres de tuile en surcharge, en-tetes
; PPM/PPT concatenes, plans composants float32 reduits, scratch
; par tuile (codeblocks, precincts, arbres d'etiquettes, paquets,
; donnees de segments accumulees, coefficients, DWT). Si workCap
; < 16384, retour 3 avec workNeed=16384 (amorce : l'appel suivant
; parse l'en-tete et pose le besoin exact, toujours croissant).
; ============================================================================

; ---- etat (work+0, 1024 o) : champs qword sauf mention
%define JP2_ST_BUF      0
%define JP2_ST_LEN      8
%define JP2_ST_INFO     16
%define JP2_ST_THUMB    24
%define JP2_ST_CS       32      ; pointeur codestream dans buf
%define JP2_ST_CSLEN    40
%define JP2_ST_STAGE    48
%define JP2_ST_RET      56
%define JP2_ST_COLR     64      ; enum colr (16 sRGB,17 gris,18 sYCC,0 autre)
%define JP2_ST_CDEF     72      ; ordre canaux: 4 octets + alpha+1 octet 4
%define JP2_ST_XSIZ     80
%define JP2_ST_YSIZ     88
%define JP2_ST_XOSIZ    96
%define JP2_ST_YOSIZ    104
%define JP2_ST_XTSIZ    112
%define JP2_ST_YTSIZ    120
%define JP2_ST_XTOSIZ   128
%define JP2_ST_YTOSIZ   136
%define JP2_ST_CSIZ     144
%define JP2_ST_NTX      152
%define JP2_ST_NTY      160
%define JP2_ST_NTILES   168
%define JP2_ST_LAYERS   176
%define JP2_ST_PROG     184
%define JP2_ST_MCT      192
%define JP2_ST_SCOD     200
%define JP2_ST_D        208     ; resolutions abandonnees
%define JP2_ST_OUTW     216
%define JP2_ST_OUTH     224
%define JP2_ST_WORKNEED 232
%define JP2_ST_NPARTS   240
%define JP2_ST_NOVERRIDE 248
%define JP2_ST_PPM_LEN  256
%define JP2_ST_PPT_LEN  264
%define JP2_ST_MINNL    272
%define JP2_ST_TILES    280     ; pointeurs zones work
%define JP2_ST_PARTS    288
%define JP2_ST_OVERRIDES 296
%define JP2_ST_PPM      304
%define JP2_ST_PPT      312
%define JP2_ST_PLANES   320     ; 4 pointeurs 320..352
%define JP2_ST_SCRATCH  352
%define JP2_ST_SCRATCHCAP 360
%define JP2_ST_POCMAIN  368     ; pointeur POC principal (dans work)
%define JP2_ST_PARAMS   376     ; pointeur parametres principaux (4*512)
%define JP2_ST_COMP     384     ; pointeur infos composants (4*64)
%define JP2_ST_TILECUR  392
%define JP2_ST_BITPOS   400     ; lecteur de bits en-tete paquet
%define JP2_ST_PPM_PREV 408     ; lecteur PPM persistant entre tuiles
%define JP2_ST_PPM_CUR  416
%define JP2_ST_PPM_LEFT 424
%define JP2_ST_EXTRA    432     ; reduction supplementaire conversion
%define JP2_ST_TMP      440     ; 440..1024 scratch helpers

; infos composant (64 o) : depth,sign,xr,yr,rw,rh,ox,oy (qwords)
; parametres composant (512 o) :
%define JP2_CP_NL       0
%define JP2_CP_CBW      8       ; exposant taille codeblock (2..10)
%define JP2_CP_CBH      16
%define JP2_CP_STYLE    24
%define JP2_CP_TRANS    32      ; 0=9/7, 1=5/3
%define JP2_CP_QSTYLE   40
%define JP2_CP_GUARD    48
%define JP2_CP_PRECFLAG 56
%define JP2_CP_PREC     64      ; 33 octets ppx|ppy<<4 par resolution
%define JP2_CP_QEXP     128     ; 97 octets exposants par sous-bande
%define JP2_CP_QMANT    256     ; 97 mots mantisses
; POC (1600 o) : +0 nombre segments, +8 segments 32*48
;   segment : rs,cs,lye,re,ce,prog (qwords)
; tuile (128 o) :
%define JP2_TILE_OVERRIDE 0     ; pointeur bloc surcharge ou -1
%define JP2_TILE_FIRSTPART 8
%define JP2_TILE_NPARTS 16
%define JP2_TILE_POC    24      ; pointeur POC effectif
%define JP2_TILE_SCOD   32
%define JP2_TILE_PROG   40
%define JP2_TILE_LAYERS 48
%define JP2_TILE_MCT    56
; partie de tuile (48 o) : tile, data_off, data_end, ppt_off, ppt_len, tpsot
; bloc surcharge tuile (3712 o) : params 4*512, POC 1600, drapeaux 64

; ---- tables MQ (47 etats : qe u16, nmps u8, nlps u8, switch u8, pad)
align 8
Jp2MqStates:
    dw 0x5601
    db 1,1,1,0,0,0
    dw 0x3401
    db 2,6,0,0,0,0
    dw 0x1801
    db 3,9,0,0,0,0
    dw 0x0AC1
    db 4,12,0,0,0,0
    dw 0x0521
    db 5,29,0,0,0,0
    dw 0x0221
    db 38,33,0,0,0,0
    dw 0x5601
    db 7,6,1,0,0,0
    dw 0x5401
    db 8,14,0,0,0,0
    dw 0x4801
    db 9,14,0,0,0,0
    dw 0x3801
    db 10,14,0,0,0,0
    dw 0x3001
    db 11,17,0,0,0,0
    dw 0x2401
    db 12,18,0,0,0,0
    dw 0x1C01
    db 13,20,0,0,0,0
    dw 0x1601
    db 29,21,0,0,0,0
    dw 0x5601
    db 15,14,1,0,0,0
    dw 0x5401
    db 16,14,0,0,0,0
    dw 0x5101
    db 17,15,0,0,0,0
    dw 0x4801
    db 18,16,0,0,0,0
    dw 0x3801
    db 19,17,0,0,0,0
    dw 0x3401
    db 20,18,0,0,0,0
    dw 0x3001
    db 21,19,0,0,0,0
    dw 0x2801
    db 22,19,0,0,0,0
    dw 0x2401
    db 23,20,0,0,0,0
    dw 0x2201
    db 24,21,0,0,0,0
    dw 0x1C01
    db 25,22,0,0,0,0
    dw 0x1801
    db 26,23,0,0,0,0
    dw 0x1601
    db 27,24,0,0,0,0
    dw 0x1401
    db 28,25,0,0,0,0
    dw 0x1201
    db 29,26,0,0,0,0
    dw 0x1101
    db 30,27,0,0,0,0
    dw 0x0AC1
    db 31,28,0,0,0,0
    dw 0x09C1
    db 32,29,0,0,0,0
    dw 0x08A1
    db 33,30,0,0,0,0
    dw 0x0521
    db 34,31,0,0,0,0
    dw 0x0441
    db 35,32,0,0,0,0
    dw 0x02A1
    db 36,33,0,0,0,0
    dw 0x0221
    db 37,34,0,0,0,0
    dw 0x0141
    db 38,35,0,0,0,0
    dw 0x0111
    db 39,36,0,0,0,0
    dw 0x0085
    db 40,37,0,0,0,0
    dw 0x0049
    db 41,38,0,0,0,0
    dw 0x0025
    db 42,39,0,0,0,0
    dw 0x0015
    db 43,40,0,0,0,0
    dw 0x0009
    db 44,41,0,0,0,0
    dw 0x0005
    db 45,42,0,0,0,0
    dw 0x0001
    db 45,43,0,0,0,0
    dw 0x5601
    db 46,46,0,0,0,0

; constantes flottantes DWT 9/7 + ICT
align 8
Jp2F64Alpha: dq -1.586134342059924
Jp2F64Beta:  dq -0.052980118572961
Jp2F64Gamma: dq 0.882911075530934
Jp2F64Delta: dq 0.443506852043971
Jp2F64K:     dq 1.230174104914001
Jp2F64InvK:  dq 0.812893066115961
Jp2F32_1:    dd 1.0
Jp2F32Half:  dd 0.5
Jp2F32_255:  dd 255.0
Jp2F32_0:    dd 0.0
Jp2F32Alpha: dd -1.586134342059924
Jp2F32Beta:  dd -0.052980118572961
Jp2F32Gamma: dd 0.882911075530934
Jp2F32Delta: dd 0.443506852043971
Jp2F32K:     dd 1.230174104914001
Jp2F32InvK:  dd 0.812893066115961
Jp2F32Quarter: dd 0.25
align 16
Jp2F32SignMask: dd 0x80000000,0,0,0

; ---- helpers internes. Convention : r12=etat, r13=buf, r14=info,
; r15=len. Helpers preserven rbx,rbp,rdi,rsi,r12-r15 sauf mention.
; Echec : eax=0, etat ST_STAGE/ST_RET poses. Succes : eax=1 sauf mention.

; Jp2SetStage(edx=etape)
Jp2SetStage:
    mov [r12+JP2_ST_STAGE],rdx
    mov eax,edx
    shl eax,8
    or eax,70
    mov [r14+INF_DETAIL],eax
    ret

; Jp2Fail(edx=etape, ecx=retour) -> eax=0
Jp2Fail:
    mov [r12+JP2_ST_STAGE],rdx
    mov [r12+JP2_ST_RET],rcx
    mov eax,edx
    shl eax,8
    or eax,70
    mov [r14+INF_DETAIL],eax
    xor eax,eax
    ret

; Jp2Charge(rdx=unites) -> eax 1/0 (budget, detail 33 si depasse)
Jp2Charge:
    mov rcx,r14
    call BudgetCharge
    test eax,eax
    jnz .ok
    mov qword [r12+JP2_ST_RET],0
.ok:
    ret

; Jp2CeilDiv(rax=a signe, rcx=b>0) -> rax=ceil(a/b), ecrase rdx
Jp2CeilDiv:
    test rax,rax
    jns .pos
    neg rax
    xor edx,edx
    div rcx
    neg rax
    ret
.pos:
    lea rax,[rax+rcx-1]
    xor edx,edx
    div rcx
    ret

; Jp2BE16(rax=ptr) -> eax ; Jp2BE32 idem. Ecrasent rcx.
Jp2BE16:
    movzx eax,word [rax]
    xchg al,ah
    ret
Jp2BE32:
    mov eax,[rax]
    bswap eax
    ret

; Jp2Zero(rcx=ptr, rdx=len) : zeroise, preserve tout sauf rax,rcx,rdx
Jp2Zero:
    test rdx,rdx
    jz .done
    push rdi
    mov rdi,rcx
    mov rcx,rdx
    xor eax,eax
    rep stosb
    pop rdi
.done:
    ret

; Jp2Copy(rcx=dst, rdx=src, r8=len) preserve sauf rax,rcx,rdx,r8
Jp2Copy:
    test r8,r8
    jz .done
    push rdi
    push rsi
    mov rdi,rcx
    mov rsi,rdx
    mov rcx,r8
    rep movsb
    pop rsi
    pop rdi
.done:
    ret

; ---------------------------------------------------------------- entree
; DecodeJp2Native(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax
; Locaux : -8 buf, -16 len, -24 thumb, -32 info, -40 work, -48 workcap
DecodeJp2Native:
    push rbp
    mov rbp,rsp
    sub rsp,1024
    push rbx
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    test r9,r9
    jz .ret0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-32]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'2'
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],70
    cmp qword [rbp-8],0
    je .ret0
    cmp qword [rbp-16],2
    jb .unknown
    cmp qword [rbp-16],2147483647
    ja .ret0
    mov rax,[rbp-32]
    mov rcx,[rax+INF_WORKPTR]
    mov [rbp-40],rcx
    mov rcx,[rax+INF_WORKSIZE]
    mov [rbp-48],rcx
    cmp qword [rbp-40],0
    je .worksmall0
    cmp qword [rbp-48],16384
    jae .workok
.worksmall0:
    mov rax,[rbp-32]
    mov qword [rax+INF_WORKNEED],16384
    mov eax,3
    jmp .ret
.workok:
    mov r12,[rbp-40]              ; etat
    mov r13,[rbp-8]               ; buf
    mov r14,[rbp-32]              ; info
    mov r15,[rbp-16]              ; len
    mov rcx,r12
    mov edx,8192
    call Jp2Zero
    mov [r12+JP2_ST_BUF],r13
    mov [r12+JP2_ST_LEN],r15
    mov [r12+JP2_ST_INFO],r14
    mov rax,[rbp-24]
    mov [r12+JP2_ST_THUMB],rax
    lea rax,[r12+1024]
    mov [r12+JP2_ST_PARAMS],rax
    lea rax,[r12+3072]
    mov [r12+JP2_ST_COMP],rax
    lea rax,[r12+3328]
    mov [r12+JP2_ST_POCMAIN],rax
    mov qword [r12+JP2_ST_RET],0
    mov qword [r12+JP2_ST_MINNL],32
    ; cdef par defaut : ordre 0,1,2,3, alpha absent (255)
    mov dword [r12+JP2_ST_CDEF],0x03020100
    mov byte [r12+JP2_ST_CDEF+4],255
    mov edx,1
    call Jp2SetStage
    mov rdx,r15
    shr rdx,4
    add rdx,1024
    call Jp2Charge
    test eax,eax
    jz .fail
    call Jp2ParseContainer
    test eax,eax
    jz .fail
    mov edx,2
    call Jp2SetStage
    call Jp2ParseMainHeader
    test eax,eax
    jz .fail
    mov edx,4
    call Jp2SetStage
    call Jp2ScanTilesCount
    test eax,eax
    jz .fail
    call Jp2ComputeLayout
    test eax,eax
    jz .fail
    ; outCap / workCap (ComputeLayout pose src/out/scale/workneed)
    mov rax,[r12+JP2_ST_OUTW]
    imul rax,[r12+JP2_ST_OUTH]
    shl rax,2
    cmp rax,[r14+INF_OUTCAP]
    jbe .outok
    mov eax,2
    jmp .ret
.outok:
    mov rax,[r12+JP2_ST_WORKNEED]
    cmp rax,[rbp-48]
    jbe .workcapok
    mov [r14+INF_WORKNEED],rax
    mov eax,3
    jmp .ret
.workcapok:
    call Jp2FillWork
    test eax,eax
    jz .fail
    call Jp2DecodeAllTiles
    test eax,eax
    jz .fail
    mov edx,8
    call Jp2SetStage
    call Jp2ConvertOutput
    test eax,eax
    jz .fail
    mov eax,1
    jmp .ret
.unknown:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],70|(9<<8)
    mov eax,4
    jmp .ret
.fail:
    ; detail : 33 conserve si budget, sinon 70|etape<<8
    mov eax,[r14+INF_DETAIL]
    cmp al,33
    je .faildetail
    mov rax,[r12+JP2_ST_STAGE]
    shl rax,8
    or rax,70
    mov [r14+INF_DETAIL],eax
    jmp .failret
.faildetail:
    mov rax,[r12+JP2_ST_STAGE]
    shl rax,8
    or rax,33
    mov [r14+INF_DETAIL],eax
.failret:
    mov rax,[r12+JP2_ST_RET]
    ; eax = retour (0 ou 4 ; 3 si scratch tuile trop petit)
    cmp eax,3
    jne .ret
    mov rcx,[r12+JP2_ST_WORKNEED]
    mov [r14+INF_WORKNEED],rcx
    jmp .ret
.ret0:
    xor eax,eax
.ret:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    leave
    ret

; ---------------------------------------------------------------- boxes
; Jp2ParseContainer -> eax 1/0. Pose ST_CS/ST_CSLEN, ST_COLR, ST_CDEF.
; Codestream brut FF4F accepte. Conteneur : signature 12 o exacte,
; boites bornees, jp2c requis, jp2h/ihdr/colr/cdef lus, pclr/cmap
; -> retour 4 (palette non supportee).
Jp2ParseContainer:
    push rbx
    sub rsp,128
    ; brut ?
    cmp byte [r13],0xFF
    jne .container
    cmp byte [r13+1],0x4F
    jne .container
    mov [r12+JP2_ST_CS],r13
    mov [r12+JP2_ST_CSLEN],r15
    mov eax,1
    jmp .done
.container:
    cmp r15,12
    jb .unknown
    cmp dword [r13],0x0C000000
    jne .unknown
    cmp dword [r13+4],0x2020506A   ; "jP  "
    jne .unknown
    cmp dword [r13+8],0x0A870A0D
    jne .unknown
    xor ebx,ebx                     ; pos
    mov qword [rsp],0               ; jp2c trouve
.boxloop:
    lea rax,[rbx+8]
    cmp rax,r15
    ja .boxend
    lea rax,[r13+rbx]
    call Jp2BE32
    mov [rsp+8],rax                 ; longueur boite (32 bits)
    mov eax,[r13+rbx+4]
    mov [rsp+16],rax                ; type
    mov qword [rsp+24],8            ; taille en-tete
    cmp qword [rsp+8],1
    jne .notlarge
    lea rax,[rbx+16]
    cmp rax,r15
    ja .badbox
    lea rax,[r13+rbx+8]
    call Jp2BE32
    mov rcx,rax
    shl rcx,32
    lea rax,[r13+rbx+12]
    call Jp2BE32
    or rax,rcx
    mov [rsp+8],rax
    mov qword [rsp+24],16
    jmp .lenok
.notlarge:
    cmp qword [rsp+8],0
    jne .lenok
    mov rax,r15
    sub rax,rbx
    mov [rsp+8],rax
.lenok:
    mov rax,[rsp+8]
    cmp rax,[rsp+24]
    jb .badbox
    lea rax,[rbx+rax]
    cmp rax,r15
    ja .badbox
    ; type ?
    mov eax,[rsp+16]
    cmp eax,'jp2c'
    je .jp2c
    cmp eax,'jp2h'
    je .jp2h
    jmp .nextbox
.jp2c:
    lea rax,[r13+rbx]
    add rax,[rsp+24]
    mov [r12+JP2_ST_CS],rax
    mov rax,[rsp+8]
    sub rax,[rsp+24]
    mov [r12+JP2_ST_CSLEN],rax
    mov qword [rsp],1
    jmp .nextbox
.jp2h:
    lea rax,[rbx]
    add rax,[rsp+24]
    mov [rsp+32],rax                ; pos sous-boite (offset)
    mov rax,rbx
    add rax,[rsp+8]
    mov [rsp+40],rax                ; fin jp2h
.subloop:
    mov rax,[rsp+32]
    lea rax,[rax+8]
    cmp rax,[rsp+40]
    ja .nextbox
    mov rax,[rsp+32]
    lea rax,[r13+rax]
    call Jp2BE32
    mov [rsp+48],rax                ; longueur sous-boite
    mov rax,[rsp+32]
    mov eax,[r13+rax+4]
    mov [rsp+56],rax
    cmp qword [rsp+48],8
    jb .badbox
    mov rax,[rsp+32]
    add rax,[rsp+48]
    cmp rax,[rsp+40]
    ja .badbox
    mov eax,[rsp+56]
    cmp eax,'colr'
    je .colr
    cmp eax,'cdef'
    je .cdef
    cmp eax,'pclr'
    je .palette
    cmp eax,'cmap'
    je .palette
    jmp .subnext
.colr:
    cmp qword [rsp+48],11
    jb .subnext
    mov rax,[rsp+32]
    movzx eax,byte [r13+rax+8]      ; METH
    cmp eax,1
    jne .subnext
    cmp qword [rsp+48],15
    jb .subnext
    mov rax,[rsp+32]
    lea rax,[r13+rax+11]
    call Jp2BE32
    mov [r12+JP2_ST_COLR],rax
    jmp .subnext
.cdef:
    call Jp2ParseCdef               ; [rsp+32]=offset, [rsp+48]=len
    test eax,eax
    jz .done
    jmp .subnext
.palette:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.subnext:
    mov rax,[rsp+48]
    add [rsp+32],rax
    jmp .subloop
.nextbox:
    add rbx,[rsp+8]
    test rbx,rbx
    jz .badbox
    cmp rbx,r15
    jb .boxloop
.boxend:
    cmp qword [rsp],0
    je .badbox
    mov eax,1
    jmp .done
.unknown:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.badbox:
    mov edx,1
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,128
    pop rbx
    ret

; Jp2ParseCdef : [rsp+32] offset cdef, [rsp+48] longueur (cadre appelant
; decale de 8 par l'adresse de retour : on relit via rbp temporaire)
; En pratique : arguments passes dans l'etat TMP.
Jp2ParseCdef:
    ; Recupere offset/longueur depuis la pile de l'appelant :
    ; [rsp+8] = adresse retour, cadre appelant commence a [rsp+16]
    mov rax,[rsp+8+32]
    mov [r12+JP2_ST_TMP],rax
    mov rax,[rsp+8+48]
    mov [r12+JP2_ST_TMP+8],rax
    push rbx
    sub rsp,64
    cmp qword [r12+JP2_ST_TMP+8],10
    jb .bad
    mov rax,[r12+JP2_ST_TMP]
    lea rax,[r13+rax+8]
    call Jp2BE16
    mov [rsp],rax                   ; n entrees
    cmp rax,16
    ja .unsupported
    mov rax,[rsp]
    imul rax,rax,6
    add rax,10
    cmp rax,[r12+JP2_ST_TMP+8]
    ja .bad
    ; defauts : ordre identite, alpha absent ; on reconstruit :
    mov dword [rsp+8],0xFFFFFFFF    ; ordre couleur (4 octets 255)
    mov byte [rsp+12],255           ; alpha
    mov qword [rsp+16],0            ; nombre couleurs
    xor ebx,ebx
.entry:
    cmp rbx,[rsp]
    jae .entriesdone
    mov rax,[r12+JP2_ST_TMP]
    lea rax,[rax+rbx*2]
    lea rax,[r13+rax+10]
    ; entree i a offset+8+2+6i : Cn,Typ,Asoc BE16
    mov rax,[r12+JP2_ST_TMP]
    imul rcx,rbx,6
    lea rax,[r13+rax+10]
    add rax,rcx
    mov [rsp+24],rax
    call Jp2BE16
    mov [rsp+32],rax                ; Cn
    mov rax,[rsp+24]
    add rax,2
    call Jp2BE16
    mov [rsp+40],rax                ; Typ
    mov rax,[rsp+24]
    add rax,4
    call Jp2BE16
    mov [rsp+48],rax                ; Asoc
    cmp qword [rsp+32],3
    ja .unsupported
    cmp qword [rsp+40],1
    je .alpha
    cmp qword [rsp+40],0
    jne .unsupported
    ; couleur : Asoc 1..3 (R,G,B) ou 1 pour gris ; position Asoc-1
    mov rax,[rsp+48]
    test rax,rax
    jz .unsupported
    cmp rax,3
    ja .unsupported
    dec rax
    mov rcx,[rsp+32]
    mov [rsp+8+rax],cl
    inc qword [rsp+16]
    jmp .next
.alpha:
    mov rax,[rsp+32]
    mov [rsp+12],al
.next:
    inc rbx
    jmp .entry
.entriesdone:
    cmp qword [rsp+16],0
    je .unsupported
    mov eax,[rsp+8]
    mov [r12+JP2_ST_CDEF],eax
    mov al,[rsp+12]
    mov [r12+JP2_ST_CDEF+4],al
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,1
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,64
    pop rbx
    ret

; ---------------------------------------------------------------- marqueurs
; Convention parse marqueurs : rbx = offset dans codestream.
; Jp2MarkerAt(rbx=pos) -> eax=marqueur, rcx=payload ptr, rdx=payload len,
; r8=pos suivante ; eax=0 si borne depassee. Preserve rbx.
; Marqueurs sans longueur : SOC FF4F, SOD FF93, EOC FFD9, EPH FF92.
Jp2MarkerAt:
    mov rax,[r12+JP2_ST_CSLEN]
    lea rcx,[rbx+2]
    cmp rcx,rax
    ja .bad
    mov rcx,[r12+JP2_ST_CS]
    movzx eax,word [rcx+rbx]
    xchg al,ah
    cmp eax,0xFF4F
    je .nolen
    cmp eax,0xFF93
    je .nolen
    cmp eax,0xFFD9
    je .nolen
    cmp eax,0xFF92
    je .nolen
    mov rcx,[r12+JP2_ST_CSLEN]
    lea rdx,[rbx+4]
    cmp rdx,rcx
    ja .bad
    mov rcx,[r12+JP2_ST_CS]
    lea rcx,[rcx+rbx+2]
    push rax
    mov rax,rcx
    call Jp2BE16
    mov rdx,rax                     ; longueur segment (inclut 2)
    pop rax
    cmp rdx,2
    jb .bad
    lea r8,[rbx+2]
    add r8,rdx
    cmp r8,[r12+JP2_ST_CSLEN]
    ja .bad
    sub rdx,2                       ; payload len
    mov rcx,[r12+JP2_ST_CS]
    lea rcx,[rcx+rbx+4]
    ret
.nolen:
    mov rcx,[r12+JP2_ST_CS]
    lea rcx,[rcx+rbx+2]
    xor edx,edx
    lea r8,[rbx+2]
    ret
.bad:
    xor eax,eax
    ret

; Jp2ParseCod(rcx=payload, rdx=len, r8=param, r9d=main?) -> eax 1/0
; Si main : pose ST_SCOD/PROG/LAYERS/MCT. Sinon Scod dans ST_TMP.
Jp2ParseCod:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    mov [rsp+8],rdx
    mov [rsp+16],r8
    mov [rsp+24],r9
    cmp rdx,6
    jb .bad
    movzx eax,byte [rcx]
    mov [rsp+32],rax                ; Scod
    mov qword [rsp+40],1            ; offset SPcod
    test r9,r9
    jz .sp
    cmp rdx,10
    jb .bad
    movzx eax,byte [rcx+1]
    cmp eax,4
    ja .unsupported
    mov [r12+JP2_ST_PROG],rax
    lea rax,[rcx+2]
    call Jp2BE16
    test eax,eax
    jz .bad
    mov [r12+JP2_ST_LAYERS],rax
    mov rcx,[rsp]
    movzx eax,byte [rcx+4]
    cmp eax,1
    ja .bad
    mov [r12+JP2_ST_MCT],rax
    mov rax,[rsp+32]
    mov [r12+JP2_ST_SCOD],rax
    mov qword [rsp+40],5
.sp:
    mov rax,[rsp+40]
    lea rax,[rax+5]
    cmp rax,[rsp+8]
    ja .bad
    mov rcx,[rsp]
    add rcx,[rsp+40]
    mov r8,[rsp+16]
    movzx eax,byte [rcx]
    cmp eax,32
    ja .bad
    mov [r8+JP2_CP_NL],rax
    movzx eax,byte [rcx+1]
    cmp eax,8
    ja .bad
    add eax,2
    mov [r8+JP2_CP_CBW],rax
    movzx eax,byte [rcx+2]
    cmp eax,8
    ja .bad
    add eax,2
    mov [r8+JP2_CP_CBH],rax
    mov rax,[r8+JP2_CP_CBW]
    add rax,[r8+JP2_CP_CBH]
    cmp rax,12
    ja .bad
    movzx eax,byte [rcx+3]
    test eax,~0x3F
    jnz .unsupported
    mov [r8+JP2_CP_STYLE],rax
    movzx eax,byte [rcx+4]
    cmp eax,1
    ja .bad
    mov [r8+JP2_CP_TRANS],rax
    mov rax,[rsp+32]
    and rax,1
    mov [r8+JP2_CP_PRECFLAG],rax
    test rax,rax
    jz .noprec
    mov rax,[rsp+40]
    add rax,5
    add rax,[r8+JP2_CP_NL]
    inc rax
    cmp rax,[rsp+8]
    ja .bad
    ; copier precincts
    mov rcx,[rsp]
    add rcx,[rsp+40]
    add rcx,5
    lea rdx,[r8+JP2_CP_PREC]
    mov rax,[r8+JP2_CP_NL]
    inc rax
    mov [rsp+48],rax
    xor eax,eax
.precloop:
    cmp rax,[rsp+48]
    jae .precdone
    movzx r9d,byte [rcx+rax]
    mov [rdx+rax],r9b
    inc rax
    jmp .precloop
.precdone:
    jmp .ok
.noprec:
    ; precincts par defaut 15,15
    lea rdx,[r8+JP2_CP_PREC]
    xor eax,eax
.defloop:
    cmp rax,33
    jae .ok
    mov byte [rdx+rax],0xFF
    inc rax
    jmp .defloop
.ok:
    mov rax,[rsp+32]
    mov [r12+JP2_ST_TMP+400],rax    ; Scod
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,3
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,64
    pop rbx
    ret

; Jp2ParseQcd(rcx=payload, rdx=len, r8=param) -> eax 1/0
; NL du param doit etre deja pose. Styles 0/1/2.
Jp2ParseQcd:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    mov [rsp+8],rdx
    mov [rsp+16],r8
    cmp rdx,1
    jb .bad
    movzx eax,byte [rcx]
    mov rcx,rax
    and eax,31
    cmp eax,2
    ja .unsupported
    mov r8,[rsp+16]
    mov [r8+JP2_CP_QSTYLE],rax
    shr rcx,5
    mov [r8+JP2_CP_GUARD],rcx
    mov rax,[r8+JP2_CP_NL]
    lea rax,[rax*2+rax+1]           ; nbands = 3*NL+1
    mov [rsp+24],rax
    mov rax,[r8+JP2_CP_QSTYLE]
    cmp rax,1
    je .style1
    cmp rax,2
    je .style2
    ; style 0 : 1 octet par bande
    mov rax,[rsp+24]
    inc rax
    cmp rax,[rsp+8]
    ja .bad
    xor ebx,ebx
.s0loop:
    cmp rbx,[rsp+24]
    jae .ok
    mov rcx,[rsp]
    movzx eax,byte [rcx+rbx+1]
    mov rcx,rax
    shr eax,3
    mov r8,[rsp+16]
    mov [r8+JP2_CP_QEXP+rbx],al
    mov word [r8+JP2_CP_QMANT+rbx*2],0
    inc rbx
    jmp .s0loop
.style1:
    cmp qword [rsp+8],3
    jb .bad
    mov rax,[rsp]
    inc rax
    call Jp2BE16
    mov [rsp+32],rax
    ; expansion derivee E-5 : eps_b = eps0 (r=0), eps0-(r-1) (r>0), mu_b = mu0
    xor ebx,ebx                   ; bande
    mov qword [rsp+40],0          ; r
    mov qword [rsp+48],1          ; bandes dans ce niveau (1 puis 3)
.s1loop:
    cmp rbx,[rsp+24]
    jae .ok
    mov rax,[rsp+32]
    shr rax,11
    cmp qword [rsp+40],0
    je .s1expdone
    mov rcx,[rsp+40]
    dec rcx
    sub rax,rcx
.s1expdone:
    ; borner eps 0..31
    test rax,rax
    jns .s1pos
    xor eax,eax
.s1pos:
    cmp rax,31
    jbe .s1store
    mov eax,31
.s1store:
    mov r8,[rsp+16]
    mov [r8+JP2_CP_QEXP+rbx],al
    mov rax,[rsp+32]
    and eax,0x7FF
    mov [r8+JP2_CP_QMANT+rbx*2],ax
    inc rbx
    dec qword [rsp+48]
    jnz .s1loop
    inc qword [rsp+40]
    mov qword [rsp+48],3
    jmp .s1loop
.style2:
    mov rax,[rsp+24]
    lea rax,[rax*2+1]
    cmp rax,[rsp+8]
    ja .bad
    xor ebx,ebx
.s2loop:
    cmp rbx,[rsp+24]
    jae .ok
    mov rax,[rsp]
    lea rax,[rax+rbx*2+1]
    call Jp2BE16
    mov rcx,rax
    shr eax,11
    mov r8,[rsp+16]
    mov [r8+JP2_CP_QEXP+rbx],al
    mov rax,rcx
    and eax,0x7FF
    mov [r8+JP2_CP_QMANT+rbx*2],ax
    inc rbx
    jmp .s2loop
.ok:
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,3
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,64
    pop rbx
    ret

; Jp2ParsePoc(rcx=payload, rdx=len, r8=poc ptr) -> eax 1/0
Jp2ParsePoc:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    mov [rsp+8],rdx
    mov [rsp+16],r8
    mov qword [rsp+24],7            ; taille segment
    cmp qword [r12+JP2_ST_CSIZ],257
    jb .segsizeok
    mov qword [rsp+24],9
.segsizeok:
    mov rax,[rsp+8]
    xor edx,edx
    div qword [rsp+24]
    test rdx,rdx
    jnz .bad
    test rax,rax
    jz .bad
    cmp rax,32
    ja .unsupported
    mov r8,[rsp+16]
    mov [r8],rax
    mov [rsp+32],rax
    xor ebx,ebx
.segloop:
    cmp rbx,[rsp+32]
    jae .ok
    mov rax,rbx
    imul rax,[rsp+24]
    add rax,[rsp]
    mov [rsp+40],rax                ; ptr segment
    mov r8,[rsp+16]
    lea r8,[r8+8]
    imul rax,rbx,48
    add r8,rax
    mov [rsp+48],r8                 ; dst segment
    mov rcx,[rsp+40]
    movzx eax,byte [rcx]
    mov [r8],rax                    ; rs
    cmp qword [rsp+24],9
    je .wide
    movzx eax,byte [rcx+1]
    mov [r8+8],rax                  ; cs
    lea rax,[rcx+2]
    call Jp2BE16
    mov r8,[rsp+48]
    mov [r8+16],rax                 ; lye
    mov rcx,[rsp+40]
    movzx eax,byte [rcx+4]
    mov [r8+24],rax                 ; re
    movzx eax,byte [rcx+5]
    mov [r8+32],rax                 ; ce
    movzx eax,byte [rcx+6]
    mov [r8+40],rax                 ; prog
    jmp .validate
.wide:
    lea rax,[rcx+1]
    call Jp2BE16
    mov r8,[rsp+48]
    mov [r8+8],rax
    mov rcx,[rsp+40]
    lea rax,[rcx+3]
    call Jp2BE16
    mov r8,[rsp+48]
    mov [r8+16],rax
    mov rcx,[rsp+40]
    movzx eax,byte [rcx+5]
    mov [r8+24],rax
    lea rax,[rcx+6]
    call Jp2BE16
    mov r8,[rsp+48]
    mov [r8+32],rax
    mov rcx,[rsp+40]
    movzx eax,byte [rcx+8]
    mov [r8+40],rax
.validate:
    mov r8,[rsp+48]
    cmp qword [r8+40],4
    ja .unsupported
    cmp qword [r8+16],0
    je .bad
    mov rax,[r8]
    cmp rax,[r8+24]
    jae .bad
    cmp qword [r8+24],33
    ja .bad
    mov rax,[r8+8]
    cmp rax,[r8+32]
    jae .bad
    mov rax,[r8+32]
    cmp rax,[r12+JP2_ST_CSIZ]
    ja .bad
    inc rbx
    jmp .segloop
.ok:
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,3
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,64
    pop rbx
    ret

; ---------------------------------------------------------------- en-tete
; Jp2ParseMainHeader -> eax 1/0. Remplit SIZ, parametres principaux,
; POC principal, ST_PPM_LEN, ST_TMP+64 = offset premier SOT.
; TMP : +0 siz_off, +8 cod_off, +16 qcd_off, +24 poc_off,
;       +32.. coc_off[4] (32,40,48,56) -- attention chevauchement :
; on utilise TMP+128.. pour les offsets COC/QCC.
Jp2ParseMainHeader:
    push rbx
    sub rsp,192
    ; offsets marqueurs a -1
    lea rcx,[r12+JP2_ST_TMP]
    mov edx,320
    call Jp2Zero
    mov rax,-1
    mov [r12+JP2_ST_TMP],rax
    mov [r12+JP2_ST_TMP+8],rax
    mov [r12+JP2_ST_TMP+16],rax
    mov [r12+JP2_ST_TMP+24],rax
    xor ebx,ebx                     ; pos
    mov qword [rsp],0               ; SOC vu
.markerloop:
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp+8],rax                 ; marqueur
    mov [rsp+16],rcx                ; payload ptr
    mov [rsp+24],rdx                ; payload len
    mov [rsp+32],r8                 ; pos suivante
    cmp eax,0xFF90
    je .sot
    cmp eax,0xFF4F
    je .soc
    cmp qword [rsp],0
    je .bad                         ; SOC doit etre premier
    cmp eax,0xFF51
    je .siz
    cmp eax,0xFF52
    je .cod
    cmp eax,0xFF5C
    je .qcd
    cmp eax,0xFF53
    je .coc
    cmp eax,0xFF5D
    je .qcc
    cmp eax,0xFF5F
    je .poc
    cmp eax,0xFF60
    je .ppm
    cmp eax,0xFF5E
    je .unsupported                  ; RGN
    cmp eax,0xFF93
    je .bad
    cmp eax,0xFFD9
    je .bad
    ; marqueur inconnu avec longueur : sauter (TLM/PLM/COM/CRG/CAP...)
    jmp .next
.soc:
    test rbx,rbx
    jnz .bad
    mov qword [rsp],1
    jmp .next
.siz:
    mov [r12+JP2_ST_TMP],rbx
    jmp .next
.cod:
    mov [r12+JP2_ST_TMP+8],rbx
    jmp .next
.qcd:
    mov [r12+JP2_ST_TMP+16],rbx
    jmp .next
.poc:
    mov [r12+JP2_ST_TMP+24],rbx
    jmp .next
.coc:
    ; composant : 1 octet (Csiz inconnu encore si SIZ apres ; on stocke
    ; l'offset dans une liste TMP+128, max 8, resolu apres SIZ)
    mov rax,[r12+JP2_ST_TMP+120]
    cmp rax,8
    jae .bad
    mov [r12+JP2_ST_TMP+128+rax*8],rbx
    inc qword [r12+JP2_ST_TMP+120]
    jmp .next
.qcc:
    mov rax,[r12+JP2_ST_TMP+200]
    cmp rax,8
    jae .bad
    mov [r12+JP2_ST_TMP+208+rax*8],rbx
    inc qword [r12+JP2_ST_TMP+200]
    jmp .next
.ppm:
    cmp qword [rsp+24],1
    jb .bad
    mov rax,[rsp+24]
    dec rax
    add [r12+JP2_ST_PPM_LEN],rax
    jmp .next
.next:
    mov rbx,[rsp+32]
    jmp .markerloop
.sot:
    cmp qword [rsp],0
    je .bad
    mov [r12+JP2_ST_TMP+64],rbx     ; premier SOT
    cmp qword [r12+JP2_ST_TMP],-1
    je .bad
    cmp qword [r12+JP2_ST_TMP+8],-1
    je .bad
    cmp qword [r12+JP2_ST_TMP+16],-1
    je .bad
    call Jp2ApplySiz
    test eax,eax
    jz .done
    ; COD -> parametre de base, copie vers tous composants
    mov rbx,[r12+JP2_ST_TMP+8]
    call Jp2MarkerAt
    mov r8,[r12+JP2_ST_PARAMS]
    mov r9d,1
    call Jp2ParseCod
    test eax,eax
    jz .done
    ; copie param0 -> param1..3
    mov qword [rsp+40],1
.copyparam:
    cmp qword [rsp+40],4
    jae .copydone
    mov rax,[rsp+40]
    shl rax,9
    add rax,[r12+JP2_ST_PARAMS]
    mov rcx,rax
    mov rdx,[r12+JP2_ST_PARAMS]
    mov r8,512
    call Jp2Copy
    inc qword [rsp+40]
    jmp .copyparam
.copydone:
    ; COC
    mov qword [rsp+40],0
.cocloop:
    mov rax,[rsp+40]
    cmp rax,[r12+JP2_ST_TMP+120]
    jae .cocdone
    mov rbx,[r12+JP2_ST_TMP+128+rax*8]
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    call Jp2ApplyCocQcc             ; rcx=payload rdx=len, marqueur COC
    test eax,eax
    jz .done
    inc qword [rsp+40]
    jmp .cocloop
.cocdone:
    ; QCD -> tous composants
    mov rbx,[r12+JP2_ST_TMP+16]
    call Jp2MarkerAt
    mov [rsp+16],rcx
    mov [rsp+24],rdx
    mov qword [rsp+40],0
.qcdloop:
    cmp qword [rsp+40],4
    jae .qcddone
    mov rcx,[rsp+16]
    mov rdx,[rsp+24]
    mov rax,[rsp+40]
    shl rax,9
    add rax,[r12+JP2_ST_PARAMS]
    mov r8,rax
    call Jp2ParseQcd
    test eax,eax
    jz .done
    inc qword [rsp+40]
    jmp .qcdloop
.qcddone:
    ; QCC
    mov qword [rsp+40],0
.qccloop:
    mov rax,[rsp+40]
    cmp rax,[r12+JP2_ST_TMP+200]
    jae .qccdone
    mov rbx,[r12+JP2_ST_TMP+208+rax*8]
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    call Jp2ApplyCocQcc
    test eax,eax
    jz .done
    inc qword [rsp+40]
    jmp .qccloop
.qccdone:
    ; POC principal
    cmp qword [r12+JP2_ST_TMP+24],-1
    je .nopoc
    mov rbx,[r12+JP2_ST_TMP+24]
    call Jp2MarkerAt
    mov r8,[r12+JP2_ST_POCMAIN]
    call Jp2ParsePoc
    test eax,eax
    jz .done
.nopoc:
    ; NL min
    mov qword [rsp+40],0
.minloop:
    mov rax,[rsp+40]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .mindone
    shl rax,9
    add rax,[r12+JP2_ST_PARAMS]
    mov rax,[rax+JP2_CP_NL]
    cmp rax,[r12+JP2_ST_MINNL]
    jae .minnext
    mov [r12+JP2_ST_MINNL],rax
.minnext:
    inc qword [rsp+40]
    jmp .minloop
.mindone:
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,2
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,192
    pop rbx
    ret

; Jp2ApplySiz : lit SIZ a TMP+0, remplit etat + infos composants.
Jp2ApplySiz:
    push rbx
    sub rsp,128
    mov rbx,[r12+JP2_ST_TMP]
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp],rcx
    mov [rsp+8],rdx
    cmp rdx,36
    jb .bad
    ; champs BE32 aux offsets 2,6,10,14,18,22,26,30
    mov qword [rsp+16],0
.fieldloop:
    cmp qword [rsp+16],8
    jae .fieldsdone
    mov rax,[rsp+16]
    lea rax,[rax*4+2]
    add rax,[rsp]
    call Jp2BE32
    mov rcx,[rsp+16]
    mov [r12+JP2_ST_XSIZ+rcx*8],rax
    inc qword [rsp+16]
    jmp .fieldloop
.fieldsdone:
    mov rax,[rsp]
    add rax,34
    call Jp2BE16
    mov [r12+JP2_ST_CSIZ],rax
    test rax,rax
    jz .bad
    cmp rax,4
    ja .unsupported
    mov rax,[r12+JP2_ST_CSIZ]
    lea rax,[rax*2+rax+36]
    cmp rax,[rsp+8]
    ja .bad
    ; validations geometrie
    mov rax,[r12+JP2_ST_XSIZ]
    cmp rax,[r12+JP2_ST_XOSIZ]
    jbe .bad
    mov rax,[r12+JP2_ST_YSIZ]
    cmp rax,[r12+JP2_ST_YOSIZ]
    jbe .bad
    cmp qword [r12+JP2_ST_XTSIZ],0
    je .bad
    cmp qword [r12+JP2_ST_YTSIZ],0
    je .bad
    mov rax,[r12+JP2_ST_XTOSIZ]
    cmp rax,[r12+JP2_ST_XOSIZ]
    ja .bad
    mov rax,[r12+JP2_ST_YTOSIZ]
    cmp rax,[r12+JP2_ST_YOSIZ]
    ja .bad
    mov rax,[r12+JP2_ST_XSIZ]
    sub rax,[r12+JP2_ST_XOSIZ]
    cmp rax,16777216
    ja .unsupported
    mov rcx,[r12+JP2_ST_YSIZ]
    sub rcx,[r12+JP2_ST_YOSIZ]
    cmp rcx,16777216
    ja .unsupported
    imul rax,rcx
    cmp rax,67108864
    ja .unsupported
    ; tuiles
    mov rax,[r12+JP2_ST_XSIZ]
    sub rax,[r12+JP2_ST_XTOSIZ]
    mov rcx,[r12+JP2_ST_XTSIZ]
    call Jp2CeilDiv
    mov [r12+JP2_ST_NTX],rax
    mov rax,[r12+JP2_ST_YSIZ]
    sub rax,[r12+JP2_ST_YTOSIZ]
    mov rcx,[r12+JP2_ST_YTSIZ]
    call Jp2CeilDiv
    mov [r12+JP2_ST_NTY],rax
    imul rax,[r12+JP2_ST_NTX]
    mov [r12+JP2_ST_NTILES],rax
    cmp rax,1048576
    ja .unsupported
    test rax,rax
    jz .bad
    ; composants
    mov qword [rsp+16],0
.comploop:
    mov rax,[rsp+16]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .compdone
    mov rcx,[rsp]
    lea rcx,[rcx+rax*2]
    add rcx,rax
    add rcx,36                      ; ptr entree composant
    mov [rsp+24],rcx
    mov rax,[rsp+16]
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov [rsp+32],rax                ; dst info
    mov rcx,[rsp+24]
    movzx eax,byte [rcx]
    mov rdx,rax
    and eax,127
    inc eax
    cmp eax,16
    ja .unsupported
    mov rcx,[rsp+32]
    mov [rcx],rax                   ; depth
    shr rdx,7
    mov [rcx+8],rdx                 ; sign
    mov rcx,[rsp+24]
    movzx eax,byte [rcx+1]
    test eax,eax
    jz .bad
    mov rcx,[rsp+32]
    mov [rcx+16],rax                ; xr
    mov rcx,[rsp+24]
    movzx eax,byte [rcx+2]
    test eax,eax
    jz .bad
    mov rcx,[rsp+32]
    mov [rcx+24],rax                ; yr
    inc qword [rsp+16]
    jmp .comploop
.compdone:
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,2
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,128
    pop rbx
    ret

; Jp2ApplyCocQcc(rcx=payload, rdx=len, eax=marqueur) : applique COC ou
; QCC au parametre principal du composant vise.
Jp2ApplyCocQcc:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    mov [rsp+8],rdx
    mov [rsp+16],rax
    cmp qword [r12+JP2_ST_CSIZ],257
    jae .wide
    cmp rdx,1
    jb .bad
    movzx eax,byte [rcx]
    mov [rsp+24],rax
    inc qword [rsp]
    dec qword [rsp+8]
    jmp .compok
.wide:
    cmp rdx,2
    jb .bad
    mov rax,rcx
    call Jp2BE16
    mov [rsp+24],rax
    add qword [rsp],2
    sub qword [rsp+8],2
.compok:
    mov rax,[rsp+24]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .bad
    shl rax,9
    add rax,[r12+JP2_ST_PARAMS]
    mov r8,rax
    mov rcx,[rsp]
    mov rdx,[rsp+8]
    cmp qword [rsp+16],0xFF53
    je .coc
    call Jp2ParseQcd
    jmp .done
.coc:
    xor r9d,r9d
    call Jp2ParseCod
.done:
    add rsp,64
    pop rbx
    ret
.bad:
    mov edx,3
    xor ecx,ecx
    call Jp2Fail
    add rsp,64
    pop rbx
    ret

; ---------------------------------------------------------------- tuiles
; Jp2ScanTilesCount -> eax 1/0. Valide SOT/en-tetes de tuile, compte
; parties, octets PPT, surcharges (occurrences), met a jour NL min.
; Ne remplit pas encore les tables (layout pas encore calcule).
Jp2ScanTilesCount:
    push rbx
    sub rsp,192
    mov rbx,[r12+JP2_ST_TMP+64]     ; premier SOT
    mov qword [r12+JP2_ST_NPARTS],0
    mov qword [r12+JP2_ST_NOVERRIDE],0
    mov qword [r12+JP2_ST_PPT_LEN],0
.partloop:
    cmp rbx,[r12+JP2_ST_CSLEN]
    jae .doneparts
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    cmp eax,0xFFD9
    je .doneparts
    cmp eax,0xFF90
    jne .bad
    cmp rdx,8
    jb .bad
    mov [rsp],rcx                   ; payload SOT
    mov [rsp+8],rbx                 ; debut partie
    mov rax,rcx
    call Jp2BE16
    cmp rax,[r12+JP2_ST_NTILES]
    jae .bad
    mov [rsp+16],rax                ; Isot
    mov rax,[rsp]
    add rax,2
    call Jp2BE32
    mov [rsp+24],rax                ; Psot
    mov rcx,[rsp]
    movzx eax,byte [rcx+6]
    mov [rsp+32],rax                ; TPsot
    ; fin de partie
    cmp qword [rsp+24],0
    je .psot0
    mov rax,[rsp+8]
    add rax,[rsp+24]
    cmp rax,[r12+JP2_ST_CSLEN]
    ja .bad
    mov [rsp+40],rax                ; fin partie
    jmp .hdr
.psot0:
    mov rax,[r12+JP2_ST_CSLEN]
    mov [rsp+40],rax
.hdr:
    lea rbx,[rbx+12]                ; apres SOT (marqueur+segment)
    mov qword [rsp+48],0            ; surcharge dans cette partie ?
.hdrloop:
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp+56],rax
    mov [rsp+64],rcx
    mov [rsp+72],rdx
    mov [rsp+80],r8
    cmp eax,0xFF93
    je .sod
    cmp eax,0xFF52
    je .override
    cmp eax,0xFF53
    je .override
    cmp eax,0xFF5C
    je .override
    cmp eax,0xFF5D
    je .override
    cmp eax,0xFF5F
    je .override
    cmp eax,0xFF61
    je .ppt
    cmp eax,0xFF5E
    je .unsupported
    jmp .hdrnext
.override:
    mov qword [rsp+48],1
    ; NL min si COD/COC : octet NL dans payload
    cmp qword [rsp+56],0xFF52
    je .codnl
    cmp qword [rsp+56],0xFF53
    je .cocnl
    jmp .hdrnext
.codnl:
    cmp qword [rsp+72],6
    jb .bad
    mov rcx,[rsp+64]
    movzx eax,byte [rcx+5]
    jmp .nlmin
.cocnl:
    cmp qword [rsp+72],3
    jb .bad
    mov rcx,[rsp+64]
    movzx eax,byte [rcx+2]
.nlmin:
    cmp eax,32
    ja .bad
    cmp rax,[r12+JP2_ST_MINNL]
    jae .hdrnext
    mov [r12+JP2_ST_MINNL],rax
    jmp .hdrnext
.ppt:
    cmp qword [rsp+72],1
    jb .bad
    mov rax,[rsp+72]
    dec rax
    add [r12+JP2_ST_PPT_LEN],rax
.hdrnext:
    mov rbx,[rsp+80]
    cmp rbx,[rsp+40]
    ja .bad
    jmp .hdrloop
.sod:
    mov rax,[rsp+80]                ; debut donnees paquets
    cmp rax,[rsp+40]
    ja .bad
    inc qword [r12+JP2_ST_NPARTS]
    cmp qword [rsp+48],0
    je .nooverride
    inc qword [r12+JP2_ST_NOVERRIDE]
.nooverride:
    mov rbx,[rsp+40]
    cmp qword [rsp+24],0
    je .doneparts
    jmp .partloop
.doneparts:
    cmp qword [r12+JP2_ST_NPARTS],0
    je .bad
    mov eax,1
    jmp .done
.unsupported:
    mov edx,9
    mov ecx,4
    call Jp2Fail
    jmp .done
.bad:
    mov edx,4
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,192
    pop rbx
    ret

; ---------------------------------------------------------------- geometrie
; Zones TMP geometrie : +320 tcx0 +328 tcy0 +336 tcx1 +344 tcy1
; +352 nl +360 r +368 band +376 trx0 +384 try0 +392 trx1 +400 try1
; +408 bx0 +416 by0 +424 bx1 +432 by1 +440 ppx +448 ppy
; +456 npx +464 npy +472 cbwexp +480 cbhexp

; Jp2TileRect(rax=tile) -> TMP+320.. : tx0,ty0,tx1,ty1 (reutilise tcx..)
Jp2TileRect:
    push rbx
    sub rsp,64
    mov [rsp],rax
    xor edx,edx
    div qword [r12+JP2_ST_NTX]
    mov [rsp+8],rdx                ; tx
    mov [rsp+16],rax               ; ty
    mov rax,[rsp+8]
    imul rax,[r12+JP2_ST_XTSIZ]
    add rax,[r12+JP2_ST_XTOSIZ]
    mov [rsp+24],rax               ; x debut grille
    cmp rax,[r12+JP2_ST_XOSIZ]
    jae .tx0ok
    mov rax,[r12+JP2_ST_XOSIZ]
.tx0ok:
    mov [r12+JP2_ST_TMP+320],rax
    mov rax,[rsp+24]
    add rax,[r12+JP2_ST_XTSIZ]
    cmp rax,[r12+JP2_ST_XSIZ]
    jbe .tx1ok
    mov rax,[r12+JP2_ST_XSIZ]
.tx1ok:
    mov [r12+JP2_ST_TMP+336],rax
    mov rax,[rsp+16]
    imul rax,[r12+JP2_ST_YTSIZ]
    add rax,[r12+JP2_ST_YTOSIZ]
    mov [rsp+24],rax
    cmp rax,[r12+JP2_ST_YOSIZ]
    jae .ty0ok
    mov rax,[r12+JP2_ST_YOSIZ]
.ty0ok:
    mov [r12+JP2_ST_TMP+328],rax
    mov rax,[rsp+24]
    add rax,[r12+JP2_ST_YTSIZ]
    cmp rax,[r12+JP2_ST_YSIZ]
    jbe .ty1ok
    mov rax,[r12+JP2_ST_YSIZ]
.ty1ok:
    mov [r12+JP2_ST_TMP+344],rax
    add rsp,64
    pop rbx
    ret

; Jp2CompTileCoords(rax=tile, rcx=comp) -> TMP tcx0..tcy1, nl pose
; Parametres du composant : pointeur dans TMP+488 (a poser par appelant)
Jp2CompTileCoords:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    call Jp2TileRect
    mov rax,[rsp]
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov [rsp+8],rax
    mov rax,[r12+JP2_ST_TMP+320]
    mov rcx,[rsp+8]
    mov rcx,[rcx+16]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+320],rax
    mov rax,[r12+JP2_ST_TMP+336]
    mov rcx,[rsp+8]
    mov rcx,[rcx+16]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+336],rax
    mov rax,[r12+JP2_ST_TMP+328]
    mov rcx,[rsp+8]
    mov rcx,[rcx+24]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+328],rax
    mov rax,[r12+JP2_ST_TMP+344]
    mov rcx,[rsp+8]
    mov rcx,[rcx+24]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+344],rax
    mov rax,[r12+JP2_ST_TMP+488]
    mov rax,[rax+JP2_CP_NL]
    mov [r12+JP2_ST_TMP+352],rax
    add rsp,64
    pop rbx
    ret

; Jp2ResCoords : TMP r -> trx0..try1, ppx/ppy, npx/npy, cbwexp/cbhexp
; Parametre composant dans TMP+488.
Jp2ResCoords:
    push rbx
    sub rsp,64
    mov rax,[r12+JP2_ST_TMP+352]
    sub rax,[r12+JP2_ST_TMP+360]
    mov rcx,rax
    mov eax,1
    shl rax,cl
    mov [rsp],rax                   ; den
    mov rax,[r12+JP2_ST_TMP+320]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+376],rax
    mov rax,[r12+JP2_ST_TMP+336]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+392],rax
    mov rax,[r12+JP2_ST_TMP+328]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+384],rax
    mov rax,[r12+JP2_ST_TMP+344]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+400],rax
    ; precinct
    mov rax,[r12+JP2_ST_TMP+488]
    mov rcx,[r12+JP2_ST_TMP+360]
    movzx eax,byte [rax+JP2_CP_PREC+rcx]
    mov rcx,rax
    and eax,15
    mov [r12+JP2_ST_TMP+440],rax
    shr rcx,4
    mov [r12+JP2_ST_TMP+448],rcx
    ; npx/npy
    mov qword [r12+JP2_ST_TMP+456],0
    mov qword [r12+JP2_ST_TMP+464],0
    mov rax,[r12+JP2_ST_TMP+392]
    cmp rax,[r12+JP2_ST_TMP+376]
    jbe .precinctsdone
    mov rax,[r12+JP2_ST_TMP+400]
    cmp rax,[r12+JP2_ST_TMP+384]
    jbe .precinctsdone
    mov rcx,[r12+JP2_ST_TMP+440]
    mov eax,1
    shl rax,cl
    mov [rsp+8],rax
    mov rax,[r12+JP2_ST_TMP+392]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    mov rcx,[r12+JP2_ST_TMP+376]
    mov rdx,[r12+JP2_ST_TMP+440]
    sar rcx,cl
    ; attention : sar utilise cl, rdx ecrase ; refaire proprement
    mov rcx,[r12+JP2_ST_TMP+376]
    push rax
    mov rax,rcx
    mov rcx,[r12+JP2_ST_TMP+440]
    sar rax,cl
    mov rcx,rax
    pop rax
    sub rax,rcx
    mov [r12+JP2_ST_TMP+456],rax
    mov rcx,[r12+JP2_ST_TMP+448]
    mov eax,1
    shl rax,cl
    mov [rsp+8],rax
    mov rax,[r12+JP2_ST_TMP+400]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    push rax
    mov rax,[r12+JP2_ST_TMP+384]
    mov rcx,[r12+JP2_ST_TMP+448]
    sar rax,cl
    mov rcx,rax
    pop rax
    sub rax,rcx
    mov [r12+JP2_ST_TMP+464],rax
.precinctsdone:
    ; exposants codeblock bornes par precinct
    mov rax,[r12+JP2_ST_TMP+488]
    mov rax,[rax+JP2_CP_CBW]
    mov rcx,[r12+JP2_ST_TMP+440]
    cmp qword [r12+JP2_ST_TMP+360],0
    je .cbwok
    dec rcx
.cbwok:
    test rcx,rcx
    jns .cbwpos
    xor ecx,ecx
.cbwpos:
    cmp rax,rcx
    jbe .cbwstore
    mov rax,rcx
.cbwstore:
    mov [r12+JP2_ST_TMP+472],rax
    mov rax,[r12+JP2_ST_TMP+488]
    mov rax,[rax+JP2_CP_CBH]
    mov rcx,[r12+JP2_ST_TMP+448]
    cmp qword [r12+JP2_ST_TMP+360],0
    je .cbhok
    dec rcx
.cbhok:
    test rcx,rcx
    jns .cbhpos
    xor ecx,ecx
.cbhpos:
    cmp rax,rcx
    jbe .cbhstore
    mov rax,rcx
.cbhstore:
    mov [r12+JP2_ST_TMP+480],rax
    add rsp,64
    pop rbx
    ret

; Jp2BandCoords : TMP r,band -> bx0..by1
Jp2BandCoords:
    push rbx
    sub rsp,64
    cmp qword [r12+JP2_ST_TMP+360],0
    jne .detail
    mov rcx,[r12+JP2_ST_TMP+352]
    mov eax,1
    shl rax,cl
    mov [rsp],rax
    mov qword [rsp+8],0
    mov qword [rsp+16],0
    jmp .coords
.detail:
    mov rax,[r12+JP2_ST_TMP+352]
    sub rax,[r12+JP2_ST_TMP+360]
    mov [rsp+24],rax                ; sh
    lea rcx,[rax+1]
    mov eax,1
    shl rax,cl
    mov [rsp],rax                   ; den
    mov rax,[r12+JP2_ST_TMP+368]
    and rax,1
    mov rcx,[rsp+24]
    shl rax,cl
    mov [rsp+8],rax                 ; ox
    mov rax,[r12+JP2_ST_TMP+368]
    shr rax,1
    and rax,1
    mov rcx,[rsp+24]
    shl rax,cl
    mov [rsp+16],rax                ; oy
.coords:
    mov rax,[r12+JP2_ST_TMP+320]
    sub rax,[rsp+8]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+408],rax
    mov rax,[r12+JP2_ST_TMP+336]
    sub rax,[rsp+8]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+424],rax
    mov rax,[r12+JP2_ST_TMP+328]
    sub rax,[rsp+16]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+416],rax
    mov rax,[r12+JP2_ST_TMP+344]
    sub rax,[rsp+16]
    mov rcx,[rsp]
    call Jp2CeilDiv
    mov [r12+JP2_ST_TMP+432],rax
    add rsp,64
    pop rbx
    ret

; ---------------------------------------------------------------- layout
; Jp2ComputeLayout -> eax 1/0. Choix reduction, dims sortie, plans,
; zones work, ST_WORKNEED. Pose src/out/scale dans info.
Jp2ComputeLayout:
    push rbx
    sub rsp,192
    ; reduction d
    mov qword [r12+JP2_ST_D],0
    mov qword [r12+JP2_ST_EXTRA],0
    cmp qword [r12+JP2_ST_THUMB],0
    je .dchosen
.dloop:
    mov rax,[r12+JP2_ST_D]
    cmp rax,30
    jae .dchosen
    ; dims a d+1
    mov rax,[r12+JP2_ST_D]
    inc rax
    mov [rsp],rax
    call Jp2OutDimsForD             ; rax=d -> TMP+496 outw, +504 outh
    mov rax,[r12+JP2_ST_TMP+496]
    cmp rax,[r12+JP2_ST_TMP+504]
    jae .longok
    mov rax,[r12+JP2_ST_TMP+504]
.longok:
    cmp rax,[r12+JP2_ST_THUMB]
    jbe .dincdone                   ; d+1 suffit, on le prend puis stop
    inc qword [r12+JP2_ST_D]
    jmp .dloop
.dincdone:
    inc qword [r12+JP2_ST_D]
.dchosen:
    ; si thumb >= plus grand cote, d doit etre 0 : verifier
    cmp qword [r12+JP2_ST_THUMB],0
    je .dims
    xor eax,eax
    call Jp2OutDimsForD
    mov rax,[r12+JP2_ST_TMP+496]
    cmp rax,[r12+JP2_ST_TMP+504]
    jae .long0
    mov rax,[r12+JP2_ST_TMP+504]
.long0:
    cmp rax,[r12+JP2_ST_THUMB]
    ja .dims
    mov qword [r12+JP2_ST_D],0
.dims:
    ; D total -> D decode (<=MINNL) + EXTRA conversion
    mov rax,[r12+JP2_ST_D]
    cmp rax,[r12+JP2_ST_MINNL]
    jbe .ddecodeok
    sub rax,[r12+JP2_ST_MINNL]
    mov [r12+JP2_ST_EXTRA],rax
    mov rax,[r12+JP2_ST_MINNL]
    mov [r12+JP2_ST_D],rax
.ddecodeok:
    mov rax,[r12+JP2_ST_D]
    add rax,[r12+JP2_ST_EXTRA]
    call Jp2OutDimsForD
    mov rax,[r12+JP2_ST_TMP+496]
    mov [r12+JP2_ST_OUTW],rax
    mov rax,[r12+JP2_ST_TMP+504]
    mov [r12+JP2_ST_OUTH],rax
    mov rax,[r12+JP2_ST_XSIZ]
    sub rax,[r12+JP2_ST_XOSIZ]
    mov [r14+INF_SRCW],eax
    mov rax,[r12+JP2_ST_YSIZ]
    sub rax,[r12+JP2_ST_YOSIZ]
    mov [r14+INF_SRCH],eax
    mov rax,[r12+JP2_ST_OUTW]
    mov [r14+INF_OUTW],eax
    mov rax,[r12+JP2_ST_OUTH]
    mov [r14+INF_OUTH],eax
    mov rcx,[r12+JP2_ST_D]
    add rcx,[r12+JP2_ST_EXTRA]
    mov eax,1
    shl rax,cl
    mov [r14+INF_SCALE],eax
    ; plans composants : rw,rh,ox,oy
    mov qword [rsp+8],0
.planloop:
    mov rax,[rsp+8]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .plandone
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov [rsp+16],rax
    ; ox = ceil(ceil(xosiz/xr)/2^d), rw = ceil(ceil(xsiz/xr)/2^d)-ox
    mov rax,[r12+JP2_ST_XOSIZ]
    mov rcx,[rsp+16]
    mov rcx,[rcx+16]
    call Jp2CeilDiv
    mov rcx,[r12+JP2_ST_D]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    mov [rcx+48],rax                ; ox
    mov rax,[r12+JP2_ST_XSIZ]
    mov rcx,[rsp+16]
    mov rcx,[rcx+16]
    call Jp2CeilDiv
    mov rcx,[r12+JP2_ST_D]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    sub rax,[rcx+48]
    mov [rcx+32],rax                ; rw
    mov rax,[r12+JP2_ST_YOSIZ]
    mov rcx,[rsp+16]
    mov rcx,[rcx+24]
    call Jp2CeilDiv
    mov rcx,[r12+JP2_ST_D]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    mov [rcx+56],rax                ; oy
    mov rax,[r12+JP2_ST_YSIZ]
    mov rcx,[rsp+16]
    mov rcx,[rcx+24]
    call Jp2CeilDiv
    mov rcx,[r12+JP2_ST_D]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    sub rax,[rcx+56]
    mov [rcx+40],rax                ; rh
    inc qword [rsp+8]
    jmp .planloop
.plandone:
    ; layout zones : curseur a partir de 8192
    mov qword [rsp+24],8192
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_TILES],rax
    mov rax,[r12+JP2_ST_NTILES]
    shl rax,7
    add [rsp+24],rax
    call Jp2AlignCursor
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_PARTS],rax
    mov rax,[r12+JP2_ST_NPARTS]
    imul rax,rax,48
    add [rsp+24],rax
    call Jp2AlignCursor
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_OVERRIDES],rax
    mov rax,[r12+JP2_ST_NOVERRIDE]
    imul rax,rax,3712
    add [rsp+24],rax
    call Jp2AlignCursor
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_PPM],rax
    mov rax,[r12+JP2_ST_PPM_LEN]
    add [rsp+24],rax
    call Jp2AlignCursor
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_PPT],rax
    mov rax,[r12+JP2_ST_PPT_LEN]
    add [rsp+24],rax
    call Jp2AlignCursor
    ; plans
    mov qword [rsp+8],0
.planeloop:
    mov rax,[rsp+8]
    cmp rax,4
    jae .planesdone
    mov rcx,[rsp+24]
    add rcx,r12
    mov [r12+JP2_ST_PLANES+rax*8],rcx
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .planenext
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov rcx,[rax+32]
    imul rcx,[rax+40]
    shl rcx,2
    add [rsp+24],rcx
    call Jp2AlignCursor
.planenext:
    inc qword [rsp+8]
    jmp .planeloop
.planesdone:
    mov rax,[rsp+24]
    add rax,r12
    mov [r12+JP2_ST_SCRATCH],rax
    ; scratch max sur tuiles (parametres principaux)
    mov qword [rsp+32],0            ; max
    mov qword [rsp+40],0            ; tuile
.scratchloop:
    mov rax,[rsp+40]
    cmp rax,[r12+JP2_ST_NTILES]
    jae .scratchdone
    call Jp2TileScratchNeed         ; rax=tile -> rax octets
    cmp rax,[rsp+32]
    jbe .scratchnext
    mov [rsp+32],rax
.scratchnext:
    inc qword [rsp+40]
    jmp .scratchloop
.scratchdone:
    mov rax,[rsp+32]
    mov [r12+JP2_ST_SCRATCHCAP],rax
    add [rsp+24],rax
    mov rax,[rsp+24]
    mov [r12+JP2_ST_WORKNEED],rax
    mov eax,1
    add rsp,192
    pop rbx
    ret

; Jp2AlignCursor : [rsp+24] du cadre appelant aligne 64 (via pile)
; Appelant : cadre avec push rbx, sub rsp,192 ; curseur a [rsp+24]
; Ici [rsp]=ret, donc curseur a [rsp+8+24].
Jp2AlignCursor:
    mov rax,[rsp+8+24]
    add rax,63
    and rax,-64
    mov [rsp+8+24],rax
    ret

; Jp2OutDimsForD(rax=d) -> TMP+496 outw, TMP+504 outh
Jp2OutDimsForD:
    push rbx
    sub rsp,64
    mov [rsp],rax
    mov rcx,rax
    mov eax,1
    shl rax,cl
    mov [rsp+8],rax
    mov rax,[r12+JP2_ST_XSIZ]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    mov [rsp+16],rax
    mov rax,[r12+JP2_ST_XOSIZ]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    sub rcx,rax
    mov [r12+JP2_ST_TMP+496],rcx
    mov rax,[r12+JP2_ST_YSIZ]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    mov [rsp+16],rax
    mov rax,[r12+JP2_ST_YOSIZ]
    mov rcx,[rsp+8]
    call Jp2CeilDiv
    mov rcx,[rsp+16]
    sub rcx,rax
    mov [r12+JP2_ST_TMP+504],rcx
    add rsp,64
    pop rbx
    ret

; Jp2TileScratchNeed(rax=tile) -> rax octets scratch (estimation haute,
; parametres principaux). Inclut structures, paquets, segments, donnees
; (cslen), coefficients/DWT, etat tier1.
Jp2TileScratchNeed:
    push rbx
    sub rsp,256
    mov [rsp],rax                   ; tile
    mov qword [rsp+8],0             ; precincts
    mov qword [rsp+16],0            ; cblks
    mov qword [rsp+24],0            ; tag nodes
    mov qword [rsp+32],0            ; paquets
    mov qword [rsp+40],0            ; aire comp max cible
    mov qword [rsp+48],0            ; segments max total
    mov qword [rsp+56],0            ; comp
.comploop:
    mov rax,[rsp+56]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .compdone
    shl rax,9
    add rax,[r12+JP2_ST_PARAMS]
    mov [r12+JP2_ST_TMP+488],rax
    mov [rsp+64],rax
    mov rax,[rsp]
    mov rcx,[rsp+56]
    call Jp2CompTileCoords
    ; aire cible
    mov rax,[r12+JP2_ST_TMP+352]    ; nl
    sub rax,[r12+JP2_ST_D]
    jns .targetok
    xor eax,eax
.targetok:
    mov [rsp+72],rax                ; r cible
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    mov rax,[r12+JP2_ST_TMP+392]
    sub rax,[r12+JP2_ST_TMP+376]
    jns .wok
    xor eax,eax
.wok:
    mov rcx,[r12+JP2_ST_TMP+400]
    sub rcx,[r12+JP2_ST_TMP+384]
    jns .hok
    xor ecx,ecx
.hok:
    imul rax,rcx
    cmp rax,[rsp+40]
    jbe .areadone
    mov [rsp+40],rax
.areadone:
    ; resolutions 0..nl
    mov qword [rsp+80],0            ; r
.resloop:
    mov rax,[rsp+80]
    cmp rax,[r12+JP2_ST_TMP+352]
    ja .resdone
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    mov rax,[r12+JP2_ST_TMP+456]
    imul rax,[r12+JP2_ST_TMP+464]
    add [rsp+8],rax
    imul rax,[r12+JP2_ST_LAYERS]
    add [rsp+32],rax
    ; bandes
    mov qword [rsp+88],1            ; nbands
    cmp qword [rsp+80],0
    je .bandsok
    mov qword [rsp+88],3
.bandsok:
    mov qword [rsp+96],0            ; bande index (0..nbands-1)
.bandloop:
    mov rax,[rsp+96]
    cmp rax,[rsp+88]
    jae .banddone
    ; band code : r0 -> 0 ; sinon 1,2,3
    test rax,rax
    jz .bandcode
    cmp qword [rsp+80],0
    je .bandcode
    inc rax
.bandcode:
    mov [r12+JP2_ST_TMP+368],rax
    call Jp2BandCoords
    mov rax,[r12+JP2_ST_TMP+424]
    cmp rax,[r12+JP2_ST_TMP+408]
    jbe .bandnext
    mov rax,[r12+JP2_ST_TMP+432]
    cmp rax,[r12+JP2_ST_TMP+416]
    jbe .bandnext
    ; grille cblks bande
    mov rax,[r12+JP2_ST_TMP+408]
    mov rcx,[r12+JP2_ST_TMP+472]
    sar rax,cl
    mov [rsp+104],rax               ; ix0
    mov rax,[r12+JP2_ST_TMP+424]
    mov rcx,[r12+JP2_ST_TMP+472]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov [rsp+112],rax               ; ix1
    mov rax,[r12+JP2_ST_TMP+416]
    mov rcx,[r12+JP2_ST_TMP+480]
    sar rax,cl
    mov [rsp+120],rax               ; iy0
    mov rax,[r12+JP2_ST_TMP+432]
    mov rcx,[r12+JP2_ST_TMP+480]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov [rsp+128],rax               ; iy1
    mov rax,[rsp+112]
    sub rax,[rsp+104]
    mov rcx,[rsp+128]
    sub rcx,[rsp+120]
    imul rax,rcx
    add [rsp+16],rax
    ; segments max par cblk
    mov rcx,[rsp+64]
    mov rcx,[rcx+JP2_CP_STYLE]
    test rcx,5
    jz .seg1
    imul rax,rax,128
.seg1:
    add [rsp+48],rax
    ; tag nodes : approx haute (cblks bande + precincts*4) * 2 arbres
    mov rax,[rsp+112]
    sub rax,[rsp+104]
    mov rcx,[rsp+128]
    sub rcx,[rsp+120]
    imul rax,rcx
    mov rcx,[r12+JP2_ST_TMP+456]
    imul rcx,[r12+JP2_ST_TMP+464]
    lea rcx,[rcx*4]
    add rax,rcx
    lea rax,[rax*2+16]
    add [rsp+24],rax
.bandnext:
    inc qword [rsp+96]
    jmp .bandloop
.banddone:
    inc qword [rsp+80]
    jmp .resloop
.resdone:
    inc qword [rsp+56]
    jmp .comploop
.compdone:
    ; total octets
    mov rax,[rsp+8]
    shl rax,7                       ; precincts*128
    mov rcx,[rsp+16]
    imul rcx,rcx,96
    add rax,rcx
    mov rcx,[rsp+24]
    shl rcx,3                       ; tag nodes*8
    add rax,rcx
    mov rcx,[rsp+32]
    shl rcx,7                       ; paquets*128 (liste+aux 64)
    add rax,rcx
    mov rcx,[rsp+48]
    shl rcx,5                       ; segments*32
    add rax,rcx
    add rax,[r12+JP2_ST_CSLEN]      ; donnees segments
    mov rcx,[rsp+40]
    shl rcx,2                       ; aire*4
    imul rcx,rcx,40                 ; coeff/DWT/MCT marge
    add rax,rcx
    add rax,4194304                 ; etat tier1 + tables + divers
    add rax,63
    and rax,-64
    add rsp,256
    pop rbx
    ret

; Jp2FillWork -> eax 1/0. Remplit tuiles/parties/surcharges/PPM/PPT,
; zeroise plans. Suppose workCap >= workNeed (verifie par appelant).
Jp2FillWork:
    push rbx
    sub rsp,256
    ; zero tuiles
    mov rcx,[r12+JP2_ST_TILES]
    mov rdx,[r12+JP2_ST_NTILES]
    shl rdx,7
    call Jp2Zero
    mov rcx,[r12+JP2_ST_PARTS]
    mov rdx,[r12+JP2_ST_NPARTS]
    imul rdx,rdx,48
    call Jp2Zero
    mov rcx,[r12+JP2_ST_OVERRIDES]
    mov rdx,[r12+JP2_ST_NOVERRIDE]
    imul rdx,rdx,3712
    call Jp2Zero
    ; init tuiles : override=-1, poc=main, scod/prog/layers/mct principaux
    mov qword [rsp],0
.tileinit:
    mov rax,[rsp]
    cmp rax,[r12+JP2_ST_NTILES]
    jae .tileinitdone
    shl rax,7
    add rax,[r12+JP2_ST_TILES]
    mov qword [rax+JP2_TILE_OVERRIDE],-1
    mov qword [rax+JP2_TILE_FIRSTPART],-1
    mov rcx,[r12+JP2_ST_POCMAIN]
    mov [rax+JP2_TILE_POC],rcx
    mov rcx,[r12+JP2_ST_SCOD]
    mov [rax+JP2_TILE_SCOD],rcx
    mov rcx,[r12+JP2_ST_PROG]
    mov [rax+JP2_TILE_PROG],rcx
    mov rcx,[r12+JP2_ST_LAYERS]
    mov [rax+JP2_TILE_LAYERS],rcx
    mov rcx,[r12+JP2_ST_MCT]
    mov [rax+JP2_TILE_MCT],rcx
    inc qword [rsp]
    jmp .tileinit
.tileinitdone:
    ; PPM principal : concatener les Ippm (sauter Zppm et chaque Nppm
    ; 32 bits par partie de tuile ; un Ippm peut continuer au marqueur
    ; PPM suivant, rsp+16 = octets restants du chunk courant)
    mov qword [rsp+8],0             ; curseur ppm
    xor ebx,ebx
    mov qword [rsp+16],0            ; pending Nppm
.ppmloop:
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp+48],r8                 ; offset marqueur suivant
    cmp eax,0xFF90
    je .ppmdone
    cmp eax,0xFF60
    jne .ppmnext
    cmp rdx,1
    jb .bad
    lea rcx,[rcx+1]
    dec rdx
    mov [rsp+24],rcx                ; src
    mov [rsp+32],rdx                ; restant payload
.ppmchunk:
    cmp qword [rsp+32],0
    je .ppmnext
    cmp qword [rsp+16],0
    jne .ppmcopy
    cmp qword [rsp+32],4
    jb .bad
    mov rax,[rsp+24]
    call Jp2BE32
    mov [rsp+16],rax                ; Nppm
    add qword [rsp+24],4
    sub qword [rsp+32],4
    jmp .ppmchunk
.ppmcopy:
    mov rax,[rsp+16]
    cmp rax,[rsp+32]
    jbe .ppmk
    mov rax,[rsp+32]
.ppmk:
    mov [rsp+40],rax                ; k a copier (rsp+40 reutilise apres)
    mov rcx,[r12+JP2_ST_PPM]
    add rcx,[rsp+8]
    mov rdx,[rsp+24]
    mov r8,rax
    call Jp2Copy
    mov rax,[rsp+40]
    add [rsp+8],rax
    add [rsp+24],rax
    sub [rsp+32],rax
    sub [rsp+16],rax
    jmp .ppmchunk
.ppmnext:
    mov rbx,[rsp+48]
    jmp .ppmloop
.ppmdone:
    mov rax,[rsp+8]
    mov [r12+JP2_ST_PPM_LEN],rax    ; longueur reelle des Ippm concatenees
    ; parties
    mov rbx,[r12+JP2_ST_TMP+64]
    mov qword [rsp+40],0            ; index partie
    mov qword [rsp+48],0            ; index surcharge
    mov qword [rsp+56],0            ; curseur ppt
.partloop:
    cmp rbx,[r12+JP2_ST_CSLEN]
    jae .partsdone
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    cmp eax,0xFFD9
    je .partsdone
    cmp eax,0xFF90
    jne .bad
    mov [rsp+64],rcx
    mov [rsp+72],rbx
    mov rax,rcx
    call Jp2BE16
    mov [rsp+80],rax                ; Isot
    mov rax,[rsp+64]
    add rax,2
    call Jp2BE32
    mov [rsp+88],rax                ; Psot
    cmp qword [rsp+88],0
    je .psot0
    mov rax,[rsp+72]
    add rax,[rsp+88]
    mov [rsp+96],rax                ; fin partie
    jmp .partrec
.psot0:
    mov rax,[r12+JP2_ST_CSLEN]
    mov [rsp+96],rax
.partrec:
    mov rax,[rsp+40]
    imul rax,rax,48
    add rax,[r12+JP2_ST_PARTS]
    mov [rsp+104],rax
    mov rcx,[rsp+80]
    mov [rax],rcx
    mov qword [rax+8],0             ; data off (pose au SOD)
    mov rcx,[rsp+96]
    mov [rax+16],rcx                ; data end
    mov qword [rax+24],0            ; ppt off
    mov qword [rax+32],0            ; ppt len
    ; tuile : firstpart/nparts
    mov rax,[rsp+80]
    shl rax,7
    add rax,[r12+JP2_ST_TILES]
    cmp qword [rax+JP2_TILE_FIRSTPART],-1
    jne .firstok
    mov rcx,[rsp+40]
    mov [rax+JP2_TILE_FIRSTPART],rcx
.firstok:
    inc qword [rax+JP2_TILE_NPARTS]
    lea rbx,[rbx+12]
    mov qword [rsp+112],0           ; bloc surcharge courant (0=aucun)
.hdrloop:
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp+120],rax
    mov [rsp+128],rcx
    mov [rsp+136],rdx
    mov [rsp+144],r8
    cmp eax,0xFF93
    je .sod
    cmp eax,0xFF52
    je .override
    cmp eax,0xFF53
    je .override
    cmp eax,0xFF5C
    je .override
    cmp eax,0xFF5D
    je .override
    cmp eax,0xFF5F
    je .override
    cmp eax,0xFF61
    je .ppt
    jmp .hdrnext
.override:
    cmp qword [rsp+112],0
    jne .haveblock
    ; allouer bloc, copier parametres principaux
    mov rax,[rsp+48]
    imul rax,rax,3712
    add rax,[r12+JP2_ST_OVERRIDES]
    mov [rsp+112],rax
    inc qword [rsp+48]
    mov rcx,rax
    mov rdx,[r12+JP2_ST_PARAMS]
    mov r8,2048
    call Jp2Copy
    mov rax,[rsp+112]
    mov rcx,[r12+JP2_ST_POCMAIN]
    lea rdx,[rax+2048]
    mov [rax+3680],rdx              ; poc ptr bloc
    mov rcx,rdx
    mov rdx,[r12+JP2_ST_POCMAIN]
    mov r8,1600
    call Jp2Copy
    mov rax,[rsp+80]
    shl rax,7
    add rax,[r12+JP2_ST_TILES]
    mov rcx,[rsp+112]
    mov [rax+JP2_TILE_OVERRIDE],rcx
.haveblock:
    mov rax,[rsp+120]
    cmp rax,0xFF52
    je .tilecod
    cmp rax,0xFF53
    je .tilecoc
    cmp rax,0xFF5C
    je .tileqcd
    cmp rax,0xFF5D
    je .tileqcc
    ; POC tuile
    mov rcx,[rsp+128]
    mov rdx,[rsp+136]
    mov rax,[rsp+112]
    lea r8,[rax+2048]
    call Jp2ParsePoc
    test eax,eax
    jz .done
    jmp .hdrnext
.tilecod:
    mov rcx,[rsp+128]
    mov rdx,[rsp+136]
    mov r8,[rsp+112]                ; param0 bloc
    mov r9d,1
    call Jp2ParseCod
    test eax,eax
    jz .done
    ; pose scod/prog/layers/mct tuile depuis etat temporaire :
    ; Jp2ParseCod main a ecrase ST_PROG etc. ; recuperer puis restaurer
    mov rax,[rsp+80]
    shl rax,7
    add rax,[r12+JP2_ST_TILES]
    mov rcx,[r12+JP2_ST_SCOD]
    mov [rax+JP2_TILE_SCOD],rcx
    mov rcx,[r12+JP2_ST_PROG]
    mov [rax+JP2_TILE_PROG],rcx
    mov rcx,[r12+JP2_ST_LAYERS]
    mov [rax+JP2_TILE_LAYERS],rcx
    mov rcx,[r12+JP2_ST_MCT]
    mov [rax+JP2_TILE_MCT],rcx
    ; copie param0 -> autres composants du bloc
    mov qword [rsp+152],1
.tilecodcopy:
    cmp qword [rsp+152],4
    jae .hdrnext
    mov rax,[rsp+152]
    shl rax,9
    add rax,[rsp+112]
    mov rcx,rax
    mov rdx,[rsp+112]
    mov r8,512
    call Jp2Copy
    inc qword [rsp+152]
    jmp .tilecodcopy
.tilecoc:
    ; COC tuile : appliquer dans bloc
    mov rcx,[rsp+128]
    mov rdx,[rsp+136]
    mov rax,0xFF53
    mov r8,[rsp+112]
    call Jp2ApplyCocQccTile
    test eax,eax
    jz .done
    jmp .hdrnext
.tileqcd:
    mov qword [rsp+152],0
.tileqcdloop:
    cmp qword [rsp+152],4
    jae .hdrnext
    mov rcx,[rsp+128]
    mov rdx,[rsp+136]
    mov rax,[rsp+152]
    shl rax,9
    add rax,[rsp+112]
    mov r8,rax
    call Jp2ParseQcd
    test eax,eax
    jz .done
    inc qword [rsp+152]
    jmp .tileqcdloop
.tileqcc:
    mov rcx,[rsp+128]
    mov rdx,[rsp+136]
    mov rax,0xFF5D
    mov r8,[rsp+112]
    call Jp2ApplyCocQccTile
    test eax,eax
    jz .done
    jmp .hdrnext
.ppt:
    cmp qword [rsp+136],1
    jb .bad
    mov rax,[rsp+104]
    cmp qword [rax+32],0
    jne .pptappend
    mov rcx,[rsp+56]
    mov [rax+24],rcx
.pptappend:
    mov rcx,[rsp+128]
    inc rcx
    mov rdx,[rsp+136]
    dec rdx
    mov [rsp+152],rdx
    mov rax,[r12+JP2_ST_PPT]
    add rax,[rsp+56]
    mov r8,rdx
    mov rdx,rcx
    mov rcx,rax
    call Jp2Copy
    mov rax,[rsp+152]
    add [rsp+56],rax
    mov rcx,[rsp+104]
    add [rcx+32],rax
.hdrnext:
    mov rbx,[rsp+144]
    jmp .hdrloop
.sod:
    mov rax,[rsp+104]
    mov rcx,[rsp+144]
    mov [rax+8],rcx                 ; data off
    inc qword [rsp+40]
    mov rbx,[rsp+96]
    cmp qword [rsp+88],0
    je .partsdone
    jmp .partloop
.partsdone:
    ; restaurer valeurs principales ecrasees par COD tuile :
    ; relire COD principal
    mov rbx,[r12+JP2_ST_TMP+8]
    call Jp2MarkerAt
    test eax,eax
    jz .bad
    mov [rsp+120],rcx
    mov [rsp+136],rdx
    ; Scod/prog/layers/mct sans toucher params : parse dans param0
    ; principal (meme valeurs) est sans danger
    mov rcx,[rsp+120]
    mov rdx,[rsp+136]
    mov r8,[r12+JP2_ST_PARAMS]
    mov r9d,1
    call Jp2ParseCod
    test eax,eax
    jz .done
    ; tuiles sans surcharge : valeurs principales deja posees ; tuiles
    ; avec surcharge mais sans COD tuile gardent valeurs principales
    ; (posees a l'init) : correct.
    ; zero plans
    mov qword [rsp],0
.planeloop:
    mov rax,[rsp]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .planesdone
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov rdx,[rax+32]
    imul rdx,[rax+40]
    shl rdx,2
    mov rax,[rsp]
    mov rcx,[r12+JP2_ST_PLANES+rax*8]
    call Jp2Zero
    inc qword [rsp]
    jmp .planeloop
.planesdone:
    mov eax,1
    jmp .done
.bad:
    mov edx,4
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,256
    pop rbx
    ret

; Jp2ApplyCocQccTile(rcx=payload,rdx=len,eax=marqueur,r8=bloc params)
Jp2ApplyCocQccTile:
    push rbx
    sub rsp,64
    mov [rsp],rcx
    mov [rsp+8],rdx
    mov [rsp+16],rax
    mov [rsp+24],r8
    cmp qword [r12+JP2_ST_CSIZ],257
    jae .wide
    cmp rdx,1
    jb .bad
    movzx eax,byte [rcx]
    mov [rsp+32],rax
    inc qword [rsp]
    dec qword [rsp+8]
    jmp .compok
.wide:
    cmp rdx,2
    jb .bad
    mov rax,rcx
    call Jp2BE16
    mov [rsp+32],rax
    add qword [rsp],2
    sub qword [rsp+8],2
.compok:
    mov rax,[rsp+32]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .bad
    shl rax,9
    add rax,[rsp+24]
    mov r8,rax
    mov rcx,[rsp]
    mov rdx,[rsp+8]
    cmp qword [rsp+16],0xFF53
    je .coc
    call Jp2ParseQcd
    jmp .done
.coc:
    xor r9d,r9d
    call Jp2ParseCod
.done:
    add rsp,64
    pop rbx
    ret
.bad:
    mov edx,4
    xor ecx,ecx
    call Jp2Fail
    add rsp,64
    pop rbx
    ret

; ---------------------------------------------------------------- tuile
; Cadre tuile (pile, pointe par ST_TILECUR)
%define TF_TILE     0
%define TF_TILEPTR  8
%define TF_PARAMS   16
%define TF_POC      24
%define TF_PROG     32
%define TF_LAYERS   40
%define TF_SCOD     48
%define TF_MCT      56
%define TF_CURSOR   64      ; offset scratch courant
%define TF_PREC     72
%define TF_NPREC    80
%define TF_PB       88
%define TF_NPB      96
%define TF_CBLK     104
%define TF_NCBLK    112
%define TF_PKT      120
%define TF_NPKT     128
%define TF_AUX      136
%define TF_SEG      144
%define TF_NSEG     152
%define TF_SEGDATA  160
%define TF_TAG      168
%define TF_NTAG     176
%define TF_COEFF    184
%define TF_T1       192
%define TF_BANDTAB  200
%define TF_COMPR    208
%define TF_PBCURSOR 216
%define TF_PARTIDX  224
%define TF_BODYPOS  232
%define TF_BODYEND  240
%define TF_HDRMODE  248     ; 0 inline 1 ppm 2 ppt
%define TF_PPTPTR   256
%define TF_PPTLEN   264
%define TF_SOPEXP   272
%define TF_T2PASS   280
%define TF_PLANES   288     ; 4 pointeurs
%define TF_PLANEDIM 320     ; 4*(x0,y0,w,h) qwords =128
%define TF_TMP      448     ; 448..1024
; precinct 64 : comp,r,px,py,rx,ry,first_pb,nbands
; pb 96 : prec,band,first_cblk,ncblk,gw,gh,gx0,gy0,tag_incl,tag_zbp,bx0,by0
; cblk 96 : x0,y0,w,h,comp,r,band,prec,data_off,data_len,zbp,packed
;   packed : byte0 included, byte1 lblock, byte2 numpasses, byte3 segcnt,
;            dword seg_first (bytes4-7)
; paquet 64 : comp,r,layer,prec,rx,ry,poc,prog
; segment 32 : off,len,passes,flags
; bandtab 64 : ptr,bx0,by0,w,h,band,r,comp
; compr 64 : npx,npy,px0,py0,prec_base,nl,target,ppx|ppy<<8

; Jp2ScratchAlloc(rax=octets) -> rax ptr ou 0 (ret3 pose)
Jp2ScratchAlloc:
    push rbx
    mov rbx,[r12+JP2_ST_TILECUR]
    add rax,63
    and rax,-64
    mov rcx,[rbx+TF_CURSOR]
    add rcx,rax
    cmp rcx,[r12+JP2_ST_SCRATCHCAP]
    ja .toosmall
    mov rax,[r12+JP2_ST_SCRATCH]
    add rax,[rbx+TF_CURSOR]
    mov [rbx+TF_CURSOR],rcx
    pop rbx
    ret
.toosmall:
    ; workNeed augmente : besoin actuel + deficit + marge
    mov rax,[r12+JP2_ST_WORKNEED]
    mov rcx,[rbx+TF_CURSOR]
    add rcx,rax
    ; rcx approx ; poser workneed = workneed + scratchcap/2 + 1Mio
    mov rax,[r12+JP2_ST_SCRATCHCAP]
    shr rax,1
    add rax,1048576
    add rax,[r12+JP2_ST_WORKNEED]
    mov [r12+JP2_ST_WORKNEED],rax
    mov qword [r12+JP2_ST_RET],3
    mov edx,5
    call Jp2SetStage
    xor eax,eax
    pop rbx
    ret

; Jp2DecodeAllTiles -> eax 1/0
Jp2DecodeAllTiles:
    push rbx
    sub rsp,64
    mov edx,5
    call Jp2SetStage
    mov qword [rsp],0
.tileloop:
    mov rax,[rsp]
    cmp rax,[r12+JP2_ST_NTILES]
    jae .done
    call Jp2DecodeTile
    test eax,eax
    jz .fail
    ; budget proportionnel tuile
    mov rdx,4096
    call Jp2Charge
    test eax,eax
    jz .fail
    inc qword [rsp]
    jmp .tileloop
.done:
    mov eax,1
.fail:
    add rsp,64
    pop rbx
    ret

; Jp2DecodeTile(rax=tile) -> eax 1/0
Jp2DecodeTile:
    push rbx
    sub rsp,2048
    mov [rsp+TF_TILE],rax
    mov [r12+JP2_ST_TILECUR],rsp
    shl rax,7
    add rax,[r12+JP2_ST_TILES]
    mov [rsp+TF_TILEPTR],rax
    mov rcx,[rax+JP2_TILE_OVERRIDE]
    cmp rcx,-1
    je .mainparams
    mov [rsp+TF_PARAMS],rcx
    lea rcx,[rcx+2048]
    mov [rsp+TF_POC],rcx
    jmp .tilefields
.mainparams:
    mov rax,[r12+JP2_ST_PARAMS]
    mov [rsp+TF_PARAMS],rax
    mov rax,[r12+JP2_ST_POCMAIN]
    mov [rsp+TF_POC],rax
.tilefields:
    mov rax,[rsp+TF_TILEPTR]
    mov rcx,[rax+JP2_TILE_PROG]
    mov [rsp+TF_PROG],rcx
    mov rcx,[rax+JP2_TILE_LAYERS]
    mov [rsp+TF_LAYERS],rcx
    mov rcx,[rax+JP2_TILE_SCOD]
    mov [rsp+TF_SCOD],rcx
    mov rcx,[rax+JP2_TILE_MCT]
    mov [rsp+TF_MCT],rcx
    mov qword [rsp+TF_CURSOR],0
    ; tables compr + bandtab
    mov rax,132*64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rsp+TF_COMPR],rax
    mov rcx,rax
    mov edx,132*64
    call Jp2Zero
    mov rax,528*64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rsp+TF_BANDTAB],rax
    mov rcx,rax
    mov edx,528*64
    call Jp2Zero
    ; ---- compr + comptage precincts
    mov qword [rsp+TF_NPREC],0
    mov qword [rsp+TF_TMP],0        ; comp
.comprloop:
    mov rax,[rsp+TF_TMP]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .comprdone
    shl rax,9
    add rax,[rsp+TF_PARAMS]
    mov [rsp+TF_TMP+112],rax
    mov [r12+JP2_ST_TMP+488],rax
    mov rax,[rsp+TF_TILE]
    mov rcx,[rsp+TF_TMP]
    call Jp2CompTileCoords
    mov qword [rsp+TF_TMP+8],0      ; r
.compr_r:
    mov rax,[rsp+TF_TMP+112]
    mov rax,[rax+JP2_CP_NL]
    cmp [rsp+TF_TMP+8],rax
    ja .compr_rdone
    mov rax,[rsp+TF_TMP+8]
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    ; compr ptr
    mov rax,[rsp+TF_TMP]
    imul rax,rax,33
    add rax,[rsp+TF_TMP+8]
    shl rax,6
    add rax,[rsp+TF_COMPR]
    mov [rsp+TF_TMP+120],rax
    mov rcx,[r12+JP2_ST_TMP+456]
    mov [rax],rcx
    mov rcx,[r12+JP2_ST_TMP+464]
    mov [rax+8],rcx
    mov rcx,[r12+JP2_ST_TMP+376]
    mov rdx,[r12+JP2_ST_TMP+440]
    sar rcx,cl
    ; sar ci-dessus faux si cl!=ppx : refaire
    mov rax,[r12+JP2_ST_TMP+376]
    mov rcx,[r12+JP2_ST_TMP+440]
    sar rax,cl
    mov rcx,[rsp+TF_TMP+120]
    mov [rcx+16],rax                ; px0
    mov rax,[r12+JP2_ST_TMP+384]
    mov rcx,[r12+JP2_ST_TMP+448]
    sar rax,cl
    mov rcx,[rsp+TF_TMP+120]
    mov [rcx+24],rax                ; py0
    mov rax,[rsp+TF_NPREC]
    mov [rcx+32],rax                ; prec_base
    mov rax,[rsp+TF_TMP+112]
    mov rax,[rax+JP2_CP_NL]
    mov [rcx+40],rax                ; nl
    sub rax,[r12+JP2_ST_D]
    jns .targetok
    xor eax,eax
.targetok:
    mov [rcx+48],rax                ; target
    mov rax,[r12+JP2_ST_TMP+440]
    mov rcx,[r12+JP2_ST_TMP+448]
    shl rcx,8
    or rax,rcx
    mov rcx,[rsp+TF_TMP+120]
    mov [rcx+56],rax
    mov rax,[rcx]
    imul rax,[rcx+8]
    add [rsp+TF_NPREC],rax
    inc qword [rsp+TF_TMP+8]
    jmp .compr_r
.compr_rdone:
    inc qword [rsp+TF_TMP]
    jmp .comprloop
.comprdone:
    ; precincts + pb
    mov rax,[rsp+TF_NPREC]
    shl rax,6
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rsp+TF_PREC],rax
    mov rcx,rax
    mov rdx,[rsp+TF_NPREC]
    shl rdx,6
    add rdx,64
    call Jp2Zero
    mov rax,[rsp+TF_NPREC]
    imul rax,rax,3
    mov [rsp+TF_NPB],rax
    imul rax,rax,96
    add rax,96
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rsp+TF_PB],rax
    mov rcx,rax
    mov rdx,[rsp+TF_NPB]
    imul rdx,rdx,96
    add rdx,96
    call Jp2Zero
    ; remplir precincts
    mov qword [rsp+TF_TMP],0
.precloop_c:
    mov rax,[rsp+TF_TMP]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .precdone
    shl rax,9
    add rax,[rsp+TF_PARAMS]
    mov [rsp+TF_TMP+112],rax
    mov [r12+JP2_ST_TMP+488],rax
    mov rax,[rsp+TF_TILE]
    mov rcx,[rsp+TF_TMP]
    call Jp2CompTileCoords
    ; tile rect ref pour clamp rx/ry : relire tile rect dans TMP+128..
    mov rax,[rsp+TF_TILE]
    call Jp2TileRect
    mov rax,[r12+JP2_ST_TMP+320]
    mov [rsp+TF_TMP+128],rax        ; tx0
    mov rax,[r12+JP2_ST_TMP+328]
    mov [rsp+TF_TMP+136],rax        ; ty0
    ; restaurer coords comp
    mov rax,[rsp+TF_TILE]
    mov rcx,[rsp+TF_TMP]
    call Jp2CompTileCoords
    mov qword [rsp+TF_TMP+8],0
.precloop_r:
    mov rax,[rsp+TF_TMP+112]
    mov rax,[rax+JP2_CP_NL]
    cmp [rsp+TF_TMP+8],rax
    ja .precloop_rdone
    mov rax,[rsp+TF_TMP+8]
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    mov rax,[rsp+TF_TMP]
    imul rax,rax,33
    add rax,[rsp+TF_TMP+8]
    shl rax,6
    add rax,[rsp+TF_COMPR]
    mov [rsp+TF_TMP+120],rax
    mov qword [rsp+TF_TMP+88],0     ; py
.precloop_py:
    mov rax,[rsp+TF_TMP+120]
    mov rax,[rax+8]
    cmp [rsp+TF_TMP+88],rax
    jae .precloop_pydone
    mov qword [rsp+TF_TMP+80],0     ; px
.precloop_px:
    mov rax,[rsp+TF_TMP+120]
    mov rax,[rax]
    cmp [rsp+TF_TMP+80],rax
    jae .precloop_pxdone
    mov rax,[rsp+TF_TMP+120]
    mov rax,[rax+32]
    mov rcx,[rsp+TF_TMP+88]
    mov rdx,[rsp+TF_TMP+120]
    imul rcx,[rdx]
    add rax,rcx
    add rax,[rsp+TF_TMP+80]
    mov [rsp+TF_TMP+104],rax        ; prec idx
    shl rax,6
    add rax,[rsp+TF_PREC]
    mov rcx,[rsp+TF_TMP]
    mov [rax],rcx
    mov rcx,[rsp+TF_TMP+8]
    mov [rax+8],rcx
    mov rcx,[rsp+TF_TMP+80]
    mov [rax+16],rcx
    mov rcx,[rsp+TF_TMP+88]
    mov [rax+24],rcx
    ; rx = ((px0+px) << (ppx+nl-r)) * xr, clamp tx0
    mov rcx,[rsp+TF_TMP+120]
    mov rax,[rcx+16]
    add rax,[rsp+TF_TMP+80]
    mov rcx,[rsp+TF_TMP+120]
    mov rcx,[rcx+56]
    and rcx,255                     ; ppx
    add rcx,[rsp+TF_TMP+112]
    ; attention : rcx = ppx + pointeur ; refaire proprement
    mov rcx,[rsp+TF_TMP+120]
    mov rcx,[rcx+56]
    and rcx,255
    mov rdx,[rsp+TF_TMP+112]
    add rcx,[rdx+JP2_CP_NL]
    sub rcx,[rsp+TF_TMP+8]
    shl rax,cl
    mov rcx,[rsp+TF_TMP]
    shl rcx,6
    add rcx,[r12+JP2_ST_COMP]
    imul rax,[rcx+16]               ; xr
    cmp rax,[rsp+TF_TMP+128]
    jae .rxok
    mov rax,[rsp+TF_TMP+128]
.rxok:
    mov rcx,[rsp+TF_TMP+104]
    shl rcx,6
    add rcx,[rsp+TF_PREC]
    mov [rcx+32],rax
    mov rax,[rsp+TF_TMP+120]
    mov rax,[rax+24]
    add rax,[rsp+TF_TMP+88]
    mov rcx,[rsp+TF_TMP+120]
    mov rcx,[rcx+56]
    shr rcx,8                       ; ppy
    mov rdx,[rsp+TF_TMP+112]
    add rcx,[rdx+JP2_CP_NL]
    sub rcx,[rsp+TF_TMP+8]
    shl rax,cl
    mov rcx,[rsp+TF_TMP]
    shl rcx,6
    add rcx,[r12+JP2_ST_COMP]
    imul rax,[rcx+24]               ; yr
    cmp rax,[rsp+TF_TMP+136]
    jae .ryok
    mov rax,[rsp+TF_TMP+136]
.ryok:
    mov rcx,[rsp+TF_TMP+104]
    shl rcx,6
    add rcx,[rsp+TF_PREC]
    mov [rcx+40],rax
    mov rax,[rsp+TF_TMP+104]
    lea rax,[rax+rax*2]
    mov [rcx+48],rax                ; first_pb
    mov qword [rcx+56],1
    cmp qword [rsp+TF_TMP+8],0
    je .nbandsok
    mov qword [rcx+56],3
.nbandsok:
    inc qword [rsp+TF_TMP+80]
    jmp .precloop_px
.precloop_pxdone:
    inc qword [rsp+TF_TMP+88]
    jmp .precloop_py
.precloop_pydone:
    inc qword [rsp+TF_TMP+8]
    jmp .precloop_r
.precloop_rdone:
    inc qword [rsp+TF_TMP]
    jmp .precloop_c
.precdone:
    call Jp2BuildCblks
    test eax,eax
    jz .fail
    call Jp2BuildPackets
    test eax,eax
    jz .fail
    call Jp2SortPackets
    test eax,eax
    jz .fail
    call Jp2Tier2Passes
    test eax,eax
    jz .fail
    call Jp2Tier1All
    test eax,eax
    jz .fail
    call Jp2DwtMctCopy
    test eax,eax
    jz .fail
    mov eax,1
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,2048
    pop rbx
    ret

; Jp2BuildCblks : compte/remplit cblks, tag trees, segments, bandtab.
; Cadre tuile via ST_TILECUR (rbx).
Jp2BuildCblks:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov qword [rbx+TF_TMP+200],0    ; mode 0 compte, 1 remplit
    mov qword [rbx+TF_NCBLK],0
.enum_pass:
    mov qword [rbx+TF_TMP],0        ; comp
.enum_c:
    mov rax,[rbx+TF_TMP]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .enum_cdone
    shl rax,9
    add rax,[rbx+TF_PARAMS]
    mov [rbx+TF_TMP+112],rax
    mov [r12+JP2_ST_TMP+488],rax
    mov rax,[rbx+TF_TILE]
    mov rcx,[rbx+TF_TMP]
    call Jp2CompTileCoords
    mov qword [rbx+TF_TMP+8],0      ; r
.enum_r:
    mov rax,[rbx+TF_TMP+112]
    mov rax,[rax+JP2_CP_NL]
    cmp [rbx+TF_TMP+8],rax
    ja .enum_rdone
    mov rax,[rbx+TF_TMP+8]
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    mov rax,[rbx+TF_TMP]
    imul rax,rax,33
    add rax,[rbx+TF_TMP+8]
    shl rax,6
    add rax,[rbx+TF_COMPR]
    mov [rbx+TF_TMP+120],rax
    mov qword [rbx+TF_TMP+16],0     ; band slot
.enum_band:
    mov rax,1
    cmp qword [rbx+TF_TMP+8],0
    je .nbands1
    mov rax,3
.nbands1:
    cmp [rbx+TF_TMP+16],rax
    jae .enum_banddone
    mov rax,[rbx+TF_TMP+16]
    cmp qword [rbx+TF_TMP+8],0
    je .bandcodeok
    inc rax
.bandcodeok:
    mov [rbx+TF_TMP+24],rax
    mov [r12+JP2_ST_TMP+368],rax
    call Jp2BandCoords
    ; bandtab dims (mode compte seulement, une fois)
    cmp qword [rbx+TF_TMP+200],0
    jne .bandtabdone
    mov rax,[rbx+TF_TMP]
    imul rax,rax,33
    add rax,[rbx+TF_TMP+8]
    shl rax,2
    add rax,[rbx+TF_TMP+24]
    shl rax,6
    add rax,[rbx+TF_BANDTAB]
    mov rcx,[r12+JP2_ST_TMP+408]
    mov [rax+8],rcx
    mov rcx,[r12+JP2_ST_TMP+416]
    mov [rax+16],rcx
    mov rcx,[r12+JP2_ST_TMP+424]
    sub rcx,[r12+JP2_ST_TMP+408]
    jns .bwok
    xor ecx,ecx
.bwok:
    mov [rax+24],rcx
    mov rcx,[r12+JP2_ST_TMP+432]
    sub rcx,[r12+JP2_ST_TMP+416]
    jns .bhok
    xor ecx,ecx
.bhok:
    mov [rax+32],rcx
    mov rcx,[rbx+TF_TMP+24]
    mov [rax+40],rcx
    mov rcx,[rbx+TF_TMP+8]
    mov [rax+48],rcx
    mov rcx,[rbx+TF_TMP]
    mov [rax+56],rcx
.bandtabdone:
    mov rax,[r12+JP2_ST_TMP+424]
    cmp rax,[r12+JP2_ST_TMP+408]
    jbe .enum_bandnext
    mov rax,[r12+JP2_ST_TMP+432]
    cmp rax,[r12+JP2_ST_TMP+416]
    jbe .enum_bandnext
    ; grille
    mov rax,[r12+JP2_ST_TMP+408]
    mov rcx,[r12+JP2_ST_TMP+472]
    sar rax,cl
    mov [rbx+TF_TMP+48],rax         ; ix0
    mov rax,[r12+JP2_ST_TMP+424]
    mov rcx,[r12+JP2_ST_TMP+472]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov [rbx+TF_TMP+56],rax         ; ix1
    mov rax,[r12+JP2_ST_TMP+416]
    mov rcx,[r12+JP2_ST_TMP+480]
    sar rax,cl
    mov [rbx+TF_TMP+64],rax         ; iy0
    mov rax,[r12+JP2_ST_TMP+432]
    mov rcx,[r12+JP2_ST_TMP+480]
    mov rdx,1
    shl rdx,cl
    mov rcx,rdx
    call Jp2CeilDiv
    mov [rbx+TF_TMP+72],rax         ; iy1
    mov rax,[rbx+TF_TMP+64]
    mov [rbx+TF_TMP+40],rax         ; iy
.enum_iy:
    mov rax,[rbx+TF_TMP+72]
    cmp [rbx+TF_TMP+40],rax
    jae .enum_iydone
    mov rax,[rbx+TF_TMP+48]
    mov [rbx+TF_TMP+32],rax         ; ix
.enum_ix:
    mov rax,[rbx+TF_TMP+56]
    cmp [rbx+TF_TMP+32],rax
    jae .enum_ixdone
    ; precinct de ce cblk
    mov rax,[rbx+TF_TMP+32]
    mov rcx,[r12+JP2_ST_TMP+472]
    shl rax,cl                      ; ix*cbw
    cmp qword [rbx+TF_TMP+8],0
    je .pxshift
    shl rax,1
.pxshift:
    mov rcx,[r12+JP2_ST_TMP+440]
    sar rax,cl
    mov rcx,[rbx+TF_TMP+120]
    sub rax,[rcx+16]
    mov [rbx+TF_TMP+80],rax         ; px
    mov rax,[rbx+TF_TMP+40]
    mov rcx,[r12+JP2_ST_TMP+480]
    shl rax,cl
    cmp qword [rbx+TF_TMP+8],0
    je .pyshift
    shl rax,1
.pyshift:
    mov rcx,[r12+JP2_ST_TMP+448]
    sar rax,cl
    mov rcx,[rbx+TF_TMP+120]
    sub rax,[rcx+24]
    mov [rbx+TF_TMP+88],rax         ; py
    ; bornes px/py
    cmp qword [rbx+TF_TMP+80],0
    jl .bad
    cmp qword [rbx+TF_TMP+88],0
    jl .bad
    mov rax,[rbx+TF_TMP+120]
    mov rax,[rax]
    cmp [rbx+TF_TMP+80],rax
    jae .bad
    mov rax,[rbx+TF_TMP+120]
    mov rax,[rax+8]
    cmp [rbx+TF_TMP+88],rax
    jae .bad
    mov rax,[rbx+TF_TMP+120]
    mov rax,[rax+32]
    mov rcx,[rbx+TF_TMP+88]
    mov rdx,[rbx+TF_TMP+120]
    imul rcx,[rdx]
    add rax,rcx
    add rax,[rbx+TF_TMP+80]
    mov [rbx+TF_TMP+104],rax        ; prec
    lea rax,[rax+rax*2]
    add rax,[rbx+TF_TMP+16]
    mov [rbx+TF_TMP+96],rax         ; pb
    cmp qword [rbx+TF_TMP+200],0
    je .count_cblk
    call Jp2FillOneCblk
    test eax,eax
    jz .fail
    jmp .enum_ixnext
.count_cblk:
    mov rax,[rbx+TF_TMP+96]
    imul rax,rax,96
    add rax,[rbx+TF_PB]
    inc qword [rax+24]              ; ncblk pb
    ; gx0/gy0/gw/gh provisoires : min/max ix/iy dans +48/+56/+64/+72
    cmp qword [rax+24],1
    jne .minmax
    mov rcx,[rbx+TF_TMP+104]
    mov [rax],rcx                   ; prec
    mov rcx,[rbx+TF_TMP+24]
    mov [rax+8],rcx                 ; band
    mov rcx,[rbx+TF_TMP+32]
    mov [rax+48],rcx
    mov [rax+64],rcx
    mov rcx,[rbx+TF_TMP+40]
    mov [rax+56],rcx
    mov [rax+72],rcx
    mov rcx,[r12+JP2_ST_TMP+408]
    mov [rax+80],rcx                ; bx0
    mov rcx,[r12+JP2_ST_TMP+416]
    mov [rax+88],rcx                ; by0
    jmp .countdone
.minmax:
    mov rcx,[rbx+TF_TMP+32]
    cmp rcx,[rax+48]
    jae .minxok
    mov [rax+48],rcx
.minxok:
    cmp rcx,[rax+64]
    jbe .maxxok
    mov [rax+64],rcx
.maxxok:
    mov rcx,[rbx+TF_TMP+40]
    cmp rcx,[rax+56]
    jae .minyok
    mov [rax+56],rcx
.minyok:
    cmp rcx,[rax+72]
    jbe .countdone
    mov [rax+72],rcx
.countdone:
    inc qword [rbx+TF_NCBLK]
.enum_ixnext:
    inc qword [rbx+TF_TMP+32]
    jmp .enum_ix
.enum_ixdone:
    inc qword [rbx+TF_TMP+40]
    jmp .enum_iy
.enum_iydone:
.enum_bandnext:
    inc qword [rbx+TF_TMP+16]
    jmp .enum_band
.enum_banddone:
    inc qword [rbx+TF_TMP+8]
    jmp .enum_r
.enum_rdone:
    inc qword [rbx+TF_TMP]
    jmp .enum_c
.enum_cdone:
    cmp qword [rbx+TF_TMP+200],1
    je .filldone
    ; prefix pb, gw/gh, tag nodes total
    mov qword [rbx+TF_NTAG],0
    mov qword [rsp],0               ; pb idx
    mov qword [rsp+8],0             ; cblk cursor
.prefixloop:
    mov rax,[rsp]
    cmp rax,[rbx+TF_NPB]
    jae .prefixdone
    imul rax,rax,96
    add rax,[rbx+TF_PB]
    mov rcx,[rsp+8]
    mov [rax+16],rcx                ; first_cblk
    add rcx,[rax+24]
    mov [rsp+8],rcx
    cmp qword [rax+24],0
    je .prefixnext
    mov rcx,[rax+64]
    sub rcx,[rax+48]
    inc rcx
    mov [rax+32],rcx                ; gw
    mov rcx,[rax+72]
    sub rcx,[rax+56]
    inc rcx
    mov [rax+40],rcx                ; gh
    ; nodes tag : somme niveaux
    mov rcx,[rax+32]
    mov rdx,[rax+40]
    mov qword [rsp+16],0
.tagcount:
    mov rax,rcx
    imul rax,rdx
    add [rsp+16],rax
    cmp rcx,1
    jne .taghalve
    cmp rdx,1
    je .tagcountdone
.taghalve:
    inc rcx
    shr rcx,1
    inc rdx
    shr rdx,1
    jmp .tagcount
.tagcountdone:
    mov rax,[rsp]
    imul rax,rax,96
    add rax,[rbx+TF_PB]
    mov rcx,[rbx+TF_NTAG]
    mov [rax+80-16],rcx             ; tag_incl a +64? voir ci-dessous
    ; NOTE offsets pb : +64 tag_incl, +72 tag_zbp ; bx0/by0 deplaces
    ; en TF? bx0/by0 stockes +80/+88 pendant compte, ecrases ici :
    ; on les recalcule au tier1 depuis bandtab, donc libre.
    mov rcx,[rsp+16]
    add [rbx+TF_NTAG],rcx
    mov rcx,[rbx+TF_NTAG]
    mov [rax+72],rcx                ; tag_zbp
    mov rcx,[rsp+16]
    add [rbx+TF_NTAG],rcx
.prefixnext:
    inc qword [rsp]
    jmp .prefixloop
.prefixdone:
    ; allocations cblks/cursor/tag/seg/segdata/coeff/t1
    mov rax,[rbx+TF_NCBLK]
    imul rax,rax,96
    add rax,96
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_CBLK],rax
    mov rcx,rax
    mov rdx,[rbx+TF_NCBLK]
    imul rdx,rdx,96
    add rdx,96
    call Jp2Zero
    mov rax,[rbx+TF_NPB]
    shl rax,3
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_PBCURSOR],rax
    ; cursor = first_cblk par pb
    mov qword [rsp],0
.cursorloop:
    mov rax,[rsp]
    cmp rax,[rbx+TF_NPB]
    jae .cursordone
    imul rax,rax,96
    add rax,[rbx+TF_PB]
    mov rcx,[rax+16]
    mov rax,[rsp]
    mov rdx,[rbx+TF_PBCURSOR]
    mov [rdx+rax*8],rcx
    inc qword [rsp]
    jmp .cursorloop
.cursordone:
    mov rax,[rbx+TF_NTAG]
    shl rax,3
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_TAG],rax
    mov qword [rbx+TF_TMP+200],1
    mov qword [rbx+TF_TMP+208],0    ; seg cursor
    mov qword [rbx+TF_NSEG],0
    jmp .enum_pass
.filldone:
    ; segments : TF_NSEG compte pendant remplissage
    mov rax,[rbx+TF_NSEG]
    shl rax,5
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_SEG],rax
    mov rcx,rax
    mov rdx,[rbx+TF_NSEG]
    shl rdx,5
    add rdx,64
    call Jp2Zero
    mov rax,[r12+JP2_ST_CSLEN]
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_SEGDATA],rax
    ; coeff : aire bandes cible
    mov qword [rsp+24],0
    mov qword [rsp],0
.bandarealoop:
    cmp qword [rsp],528
    jae .bandareadone
    mov rax,[rsp]
    shl rax,6
    add rax,[rbx+TF_BANDTAB]
    mov rcx,[rax+56]                ; comp
    cmp rcx,[r12+JP2_ST_CSIZ]
    jae .bandareanext
    mov rdx,[rax+48]                ; r
    ; target comp
    push rax
    mov rax,rcx
    imul rax,rax,33
    shl rax,6
    add rax,[rbx+TF_COMPR]
    mov rcx,[rax+48]
    pop rax
    cmp rdx,rcx
    ja .bandareanext
    mov rcx,[rax+24]
    imul rcx,[rax+32]
    add [rsp+24],rcx
.bandareanext:
    inc qword [rsp]
    jmp .bandarealoop
.bandareadone:
    mov rax,[rsp+24]
    shl rax,2
    imul rax,rax,6
    add rax,1048576
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_COEFF],rax
    mov rax,131072
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_T1],rax
    ; pointeurs bandtab coeff + zero
    mov [rsp+32],rax
    mov rax,[rbx+TF_COEFF]
    mov [rsp+40],rax                ; curseur coeff
    mov qword [rsp],0
.bandptrloop:
    cmp qword [rsp],528
    jae .bandptrdone
    mov rax,[rsp]
    shl rax,6
    add rax,[rbx+TF_BANDTAB]
    mov rcx,[rax+56]
    cmp rcx,[r12+JP2_ST_CSIZ]
    jae .bandptrnext
    mov rdx,[rax+48]
    push rax
    mov rax,rcx
    imul rax,rax,33
    shl rax,6
    add rax,[rbx+TF_COMPR]
    mov rcx,[rax+48]
    pop rax
    cmp rdx,rcx
    ja .bandptrnext
    mov rcx,[rsp+40]
    mov [rax],rcx
    mov rdx,[rax+24]
    imul rdx,[rax+32]
    shl rdx,2
    add [rsp+40],rdx
    mov rcx,[rax]
    push rax
    call Jp2Zero
    pop rax
.bandptrnext:
    inc qword [rsp]
    jmp .bandptrloop
.bandptrdone:
    mov rax,[rsp+40]
    mov [rbx+TF_TMP+216],rax        ; fin bandes, debut DWT/planes
    mov eax,1
    jmp .done
.bad:
    mov edx,5
    xor ecx,ecx
    call Jp2Fail
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,256
    pop rbx
    ret

; Jp2FillOneCblk : remplit cblk courant (TF_TMP champs), rbx=cadre
Jp2FillOneCblk:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_TMP+96]
    mov rcx,[rbx+TF_PBCURSOR]
    mov rax,[rcx+rax*8]
    mov [rsp],rax                   ; cblk idx
    mov rcx,[rbx+TF_TMP+96]
    mov rdx,[rbx+TF_PBCURSOR]
    inc qword [rdx+rcx*8]
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov [rsp+8],rax
    ; x0=max(bx0,ix*cbw) etc.
    mov rax,[rbx+TF_TMP+32]
    mov rcx,[r12+JP2_ST_TMP+472]
    shl rax,cl
    cmp rax,[r12+JP2_ST_TMP+408]
    jae .x0ok
    mov rax,[r12+JP2_ST_TMP+408]
.x0ok:
    mov rcx,[rsp+8]
    mov [rcx],rax
    mov [rsp+16],rax
    mov rax,[rbx+TF_TMP+32]
    inc rax
    mov rcx,[r12+JP2_ST_TMP+472]
    shl rax,cl
    cmp rax,[r12+JP2_ST_TMP+424]
    jbe .x1ok
    mov rax,[r12+JP2_ST_TMP+424]
.x1ok:
    sub rax,[rsp+16]
    mov rcx,[rsp+8]
    mov [rcx+16],rax                ; w
    mov rax,[rbx+TF_TMP+40]
    mov rcx,[r12+JP2_ST_TMP+480]
    shl rax,cl
    cmp rax,[r12+JP2_ST_TMP+416]
    jae .y0ok
    mov rax,[r12+JP2_ST_TMP+416]
.y0ok:
    mov rcx,[rsp+8]
    mov [rcx+8],rax
    mov [rsp+16],rax
    mov rax,[rbx+TF_TMP+40]
    inc rax
    mov rcx,[r12+JP2_ST_TMP+480]
    shl rax,cl
    cmp rax,[r12+JP2_ST_TMP+432]
    jbe .y1ok
    mov rax,[r12+JP2_ST_TMP+432]
.y1ok:
    sub rax,[rsp+16]
    mov rcx,[rsp+8]
    mov [rcx+24],rax                ; h
    mov rax,[rbx+TF_TMP]
    mov [rcx+32],rax
    mov rax,[rbx+TF_TMP+8]
    mov [rcx+40],rax
    mov rax,[rbx+TF_TMP+24]
    mov [rcx+48],rax
    mov rax,[rbx+TF_TMP+104]
    mov [rcx+56],rax
    mov qword [rcx+64],0
    mov qword [rcx+72],0
    mov qword [rcx+80],0
    ; packed : lblock=3, seg_first=TF_NSEG
    mov rax,[rbx+TF_NSEG]
    shl rax,32
    or rax,0x300
    mov [rcx+88],rax
    ; max segments selon style
    mov rax,[rbx+TF_TMP+112]
    mov rax,[rax+JP2_CP_STYLE]
    test rax,5
    jz .seg1
    add qword [rbx+TF_NSEG],128
    jmp .segdone
.seg1:
    inc qword [rbx+TF_NSEG]
.segdone:
    mov eax,1
    add rsp,64
    pop rbx
    ret

; Jp2BuildPackets
Jp2BuildPackets:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    ; compte max = nprec*layers
    mov rax,[rbx+TF_NPREC]
    imul rax,[rbx+TF_LAYERS]
    mov [rsp],rax
    shl rax,6
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_PKT],rax
    mov rax,[rsp]
    shl rax,6
    add rax,64
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rbx+TF_AUX],rax
    mov qword [rbx+TF_NPKT],0
    mov qword [rsp+8],0             ; prec idx
.precloop:
    mov rax,[rsp+8]
    cmp rax,[rbx+TF_NPREC]
    jae .precdone
    shl rax,6
    add rax,[rbx+TF_PREC]
    mov [rsp+16],rax
    mov qword [rsp+24],0            ; layer
.layerloop:
    mov rax,[rsp+24]
    cmp rax,[rbx+TF_LAYERS]
    jae .layerdone
    ; POC couvrant
    mov rax,[rbx+TF_POC]
    cmp qword [rax],0
    je .nopoc
    mov qword [rsp+32],0
.pocloop:
    mov rax,[rbx+TF_POC]
    mov rax,[rax]
    cmp [rsp+32],rax
    jae .notcovered
    mov rax,[rsp+32]
    imul rax,rax,48
    add rax,[rbx+TF_POC]
    lea rax,[rax+8]
    mov [rsp+40],rax
    mov rcx,[rsp+16]
    mov rcx,[rcx+8]                 ; r
    cmp rcx,[rax]
    jb .pocnext
    cmp rcx,[rax+24]
    jae .pocnext
    mov rcx,[rsp+16]
    mov rcx,[rcx]                   ; comp
    cmp rcx,[rax+8]
    jb .pocnext
    cmp rcx,[rax+32]
    jae .pocnext
    mov rcx,[rsp+24]
    cmp rcx,[rax+16]
    jae .pocnext
    mov rax,[rsp+40]
    mov rax,[rax+40]
    mov [rsp+48],rax                ; prog segment
    jmp .covered
.pocnext:
    inc qword [rsp+32]
    jmp .pocloop
.notcovered:
    jmp .layernext
.nopoc:
    mov qword [rsp+32],0
    mov rax,[rbx+TF_PROG]
    mov [rsp+48],rax
.covered:
    mov rax,[rbx+TF_NPKT]
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov rcx,[rsp+16]
    mov rdx,[rcx]
    mov [rax],rdx
    mov rdx,[rcx+8]
    mov [rax+8],rdx
    mov rdx,[rsp+24]
    mov [rax+16],rdx
    mov rdx,[rsp+8]
    mov [rax+24],rdx
    mov rdx,[rcx+32]
    mov [rax+32],rdx
    mov rdx,[rcx+40]
    mov [rax+40],rdx
    mov rdx,[rsp+32]
    mov [rax+48],rdx
    mov rdx,[rsp+48]
    mov [rax+56],rdx
    inc qword [rbx+TF_NPKT]
.layernext:
    inc qword [rsp+24]
    jmp .layerloop
.layerdone:
    inc qword [rsp+8]
    jmp .precloop
.precdone:
    mov eax,1
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,256
    pop rbx
    ret

; Jp2PktKeyField(rax=pkt ptr, rcx=field) -> rax valeur
; Champs selon prog du paquet, ordre prototype.
; prog0 LRCP: l,r,c,ry,rx,py,px ; 1 RLCP: r,l,c,ry,rx,py,px
; 2 RPCL: r,ry,rx,c,l ; 3 PCRL: ry,rx,c,r,l ; 4 CPRL: c,ry,rx,r,l
; py/px via precinct struct.
Jp2PktKeyField:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov [rsp+8],rcx
    mov rax,[rsp]
    mov rax,[rax+56]
    mov [rsp+16],rax                ; prog
    ; table de champs par prog dans code : calculer champ logique
    ; logique: 0=l 1=r 2=c 3=ry 4=rx 5=py 6=px
    cmp rax,0
    je .prog0
    cmp rax,1
    je .prog1
    cmp rax,2
    je .prog2
    cmp rax,3
    je .prog3
    ; prog4: c,ry,rx,r,l
    mov rax,[rsp+8]
    cmp rax,0
    je .logc
    cmp rax,1
    je .logry
    cmp rax,2
    je .logrx
    cmp rax,3
    je .logr
    jmp .logl
.prog0:
    mov rax,[rsp+8]
    cmp rax,0
    je .logl
    cmp rax,1
    je .logr
    cmp rax,2
    je .logc
    cmp rax,3
    je .logry
    cmp rax,4
    je .logrx
    cmp rax,5
    je .logpy
    jmp .logpx
.prog1:
    mov rax,[rsp+8]
    cmp rax,0
    je .logr
    cmp rax,1
    je .logl
    cmp rax,2
    je .logc
    cmp rax,3
    je .logry
    cmp rax,4
    je .logrx
    cmp rax,5
    je .logpy
    jmp .logpx
.prog2:
    mov rax,[rsp+8]
    cmp rax,0
    je .logr
    cmp rax,1
    je .logry
    cmp rax,2
    je .logrx
    cmp rax,3
    je .logc
    jmp .logl
.prog3:
    mov rax,[rsp+8]
    cmp rax,0
    je .logry
    cmp rax,1
    je .logrx
    cmp rax,2
    je .logc
    cmp rax,3
    je .logr
    jmp .logl
.logl:
    mov rax,[rsp]
    mov rax,[rax+16]
    jmp .done
.logr:
    mov rax,[rsp]
    mov rax,[rax+8]
    jmp .done
.logc:
    mov rax,[rsp]
    mov rax,[rax]
    jmp .done
.logrx:
    mov rax,[rsp]
    mov rax,[rax+32]
    jmp .done
.logry:
    mov rax,[rsp]
    mov rax,[rax+40]
    jmp .done
.logpx:
    mov rax,[rsp]
    mov rax,[rax+24]
    shl rax,6
    add rax,[rbx+TF_PREC]
    mov rax,[rax+16]
    jmp .done
.logpy:
    mov rax,[rsp]
    mov rax,[rax+24]
    shl rax,6
    add rax,[rbx+TF_PREC]
    mov rax,[rax+24]
.done:
    add rsp,64
    pop rbx
    ret

; Jp2SortPackets : tri stable par poc puis champs progression (radix)
Jp2SortPackets:
    push rbx
    sub rsp,4224
    mov rbx,[r12+JP2_ST_TILECUR]
    cmp qword [rbx+TF_NPKT],2
    jb .doneok
    ; passes radix : champ 6..0, octet 3..0, puis poc octet0
    ; on trie d'abord par champs (stable), ensuite par poc stable
    mov qword [rsp],6               ; champ
.fieldloop:
    cmp qword [rsp],0
    jl .pocpass
    mov qword [rsp+8],3             ; octet
.byteloop:
    cmp qword [rsp+8],0
    jl .fieldnext
    ; compter
    lea rcx,[rsp+64]
    mov edx,2048
    call Jp2Zero
    mov qword [rsp+16],0
.countloop:
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jae .countdone
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov rcx,[rsp]
    call Jp2PktKeyField
    mov rcx,[rsp+8]
    shl rcx,3
    shr rax,cl
    and rax,255
    inc qword [rsp+64+rax*8]
    inc qword [rsp+16]
    jmp .countloop
.countdone:
    ; prefix
    mov qword [rsp+24],0
    mov qword [rsp+16],0
.prefixloop:
    cmp qword [rsp+16],256
    jae .prefixdone
    mov rax,[rsp+16]
    mov rcx,[rsp+64+rax*8]
    mov rdx,[rsp+24]
    mov [rsp+64+rax*8],rdx
    add [rsp+24],rcx
    inc qword [rsp+16]
    jmp .prefixloop
.prefixdone:
    mov qword [rsp+16],0
.scatterloop:
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jae .scatterdone
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov [rsp+32],rax
    mov rcx,[rsp]
    call Jp2PktKeyField
    mov rcx,[rsp+8]
    shl rcx,3
    shr rax,cl
    and rax,255
    mov rcx,[rsp+64+rax*8]
    inc qword [rsp+64+rax*8]
    shl rcx,6
    add rcx,[rbx+TF_AUX]
    mov rdx,[rsp+32]
    mov r8,64
    call Jp2Copy
    inc qword [rsp+16]
    jmp .scatterloop
.scatterdone:
    ; copie aux -> pkt
    mov rcx,[rbx+TF_PKT]
    mov rdx,[rbx+TF_AUX]
    mov r8,[rbx+TF_NPKT]
    shl r8,6
    call Jp2Copy
    dec qword [rsp+8]
    jmp .byteloop
.fieldnext:
    dec qword [rsp]
    jmp .fieldloop
.pocpass:
    lea rcx,[rsp+64]
    mov edx,2048
    call Jp2Zero
    mov qword [rsp+16],0
.poccount:
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jae .poccountdone
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov rax,[rax+48]
    and rax,255
    inc qword [rsp+64+rax*8]
    inc qword [rsp+16]
    jmp .poccount
.poccountdone:
    mov qword [rsp+24],0
    mov qword [rsp+16],0
.pocprefix:
    cmp qword [rsp+16],256
    jae .pocprefixdone
    mov rax,[rsp+16]
    mov rcx,[rsp+64+rax*8]
    mov rdx,[rsp+24]
    mov [rsp+64+rax*8],rdx
    add [rsp+24],rcx
    inc qword [rsp+16]
    jmp .pocprefix
.pocprefixdone:
    mov qword [rsp+16],0
.pocscatter:
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jae .pocscatterdone
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov [rsp+32],rax
    mov rax,[rax+48]
    and rax,255
    mov rcx,[rsp+64+rax*8]
    inc qword [rsp+64+rax*8]
    shl rcx,6
    add rcx,[rbx+TF_AUX]
    mov rdx,[rsp+32]
    mov r8,64
    call Jp2Copy
    inc qword [rsp+16]
    jmp .pocscatter
.pocscatterdone:
    mov rcx,[rbx+TF_PKT]
    mov rdx,[rbx+TF_AUX]
    mov r8,[rbx+TF_NPKT]
    shl r8,6
    call Jp2Copy
.doneok:
    mov eax,1
    add rsp,4224
    pop rbx
    ret

; ---------------------------------------------------------------- tier2
; Lecteur bits en-tete dans TF_TMP+240 : ptr,len,pos,prev,cur,left,overrun
%define HR_PTR 240
%define HR_LEN 248
%define HR_POS 256
%define HR_PREV 264
%define HR_CUR 272
%define HR_LEFT 280
%define HR_OVER 288

; Jp2HdrBit -> eax bit (rbx=cadre)
Jp2HdrBit:
    cmp qword [rbx+TF_TMP+HR_LEFT],0
    jne .have
    mov rax,[rbx+TF_TMP+HR_POS]
    cmp rax,[rbx+TF_TMP+HR_LEN]
    jae .over
    mov rcx,[rbx+TF_TMP+HR_PTR]
    movzx eax,byte [rcx+rax]
    inc qword [rbx+TF_TMP+HR_POS]
    cmp qword [rbx+TF_TMP+HR_PREV],0xFF
    je .stuffed
    mov [rbx+TF_TMP+HR_CUR],rax
    mov qword [rbx+TF_TMP+HR_LEFT],8
    jmp .prev
.stuffed:
    and rax,0x7F
    mov [rbx+TF_TMP+HR_CUR],rax
    mov qword [rbx+TF_TMP+HR_LEFT],7
.prev:
    mov rax,[rbx+TF_TMP+HR_POS]
    dec rax
    mov rcx,[rbx+TF_TMP+HR_PTR]
    movzx eax,byte [rcx+rax]
    mov [rbx+TF_TMP+HR_PREV],rax
.have:
    dec qword [rbx+TF_TMP+HR_LEFT]
    mov rcx,[rbx+TF_TMP+HR_LEFT]
    mov rax,[rbx+TF_TMP+HR_CUR]
    shr rax,cl
    and eax,1
    ret
.over:
    inc qword [rbx+TF_TMP+HR_OVER]
    mov eax,1
    ret

; Jp2HdrBits(rax=n) -> rax valeur
Jp2HdrBits:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov qword [rsp+8],0
.loop:
    cmp qword [rsp],0
    je .done
    call Jp2HdrBit
    shl qword [rsp+8],1
    or [rsp+8],rax
    dec qword [rsp]
    jmp .loop
.done:
    mov rax,[rsp+8]
    add rsp,64
    pop rbx
    ret

; Jp2TagDecode : TF_TMP+320 pb ptr, +328 tree off (nodes), +336 gx,
; +344 gy, +352 threshold -> eax 1 si valeur < seuil, valeur TF_TMP+360
Jp2TagDecode:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    ; dimensions niveaux : feuille gw,gh ; profondeur
    mov rax,[rbx+TF_TMP+320]
    mov rcx,[rax+32]
    mov [rsp],rcx                   ; gw feuille
    mov rcx,[rax+40]
    mov [rsp+8],rcx                 ; gh
    mov qword [rsp+16],1            ; niveaux
    mov rax,[rsp]
    mov rcx,[rsp+8]
.depthloop:
    cmp rax,1
    jne .halve
    cmp rcx,1
    je .depthdone
.halve:
    inc rax
    shr rax,1
    inc rcx
    shr rcx,1
    inc qword [rsp+16]
    jmp .depthloop
.depthdone:
    mov qword [rsp+24],0            ; niveau courant 0=racine
    mov qword [rsp+104],0           ; borne basse parent
.levelloop:
    mov rax,[rsp+24]
    cmp rax,[rsp+16]
    jae .known
    ; dims niveau : feuille >> (niveaux-1-niveau) avec ceil
    mov rcx,[rsp+16]
    dec rcx
    sub rcx,[rsp+24]
    mov [rsp+32],rcx                ; shift
    mov rax,[rsp]
    mov rdx,1
    shl rdx,cl
    lea rax,[rax+rdx-1]
    shr rax,cl
    mov [rsp+40],rax                ; w niveau
    mov rax,[rsp+8]
    mov rcx,[rsp+32]
    mov rdx,1
    shl rdx,cl
    lea rax,[rax+rdx-1]
    shr rax,cl
    mov [rsp+48],rax                ; h niveau
    ; offset noeuds avant ce niveau : somme niveaux precedents
    mov qword [rsp+56],0
    mov qword [rsp+64],0            ; niveau i
.offloop:
    mov rax,[rsp+64]
    cmp rax,[rsp+24]
    jae .offdone
    mov rcx,[rsp+16]
    dec rcx
    sub rcx,[rsp+64]
    mov rax,[rsp]
    mov rdx,1
    shl rdx,cl
    lea rax,[rax+rdx-1]
    shr rax,cl
    mov [rsp+72],rax
    mov rax,[rsp+8]
    mov rdx,1
    shl rdx,cl
    lea rax,[rax+rdx-1]
    shr rax,cl
    imul rax,[rsp+72]
    add [rsp+56],rax
    inc qword [rsp+64]
    jmp .offloop
.offdone:
    ; coord niveau
    mov rax,[rbx+TF_TMP+336]
    mov rcx,[rsp+32]
    shr rax,cl
    mov [rsp+80],rax                ; cx
    mov rax,[rbx+TF_TMP+344]
    mov rcx,[rsp+32]
    shr rax,cl
    mov [rsp+88],rax                ; cy
    mov rax,[rsp+88]
    imul rax,[rsp+40]
    add rax,[rsp+80]
    add rax,[rsp+56]
    add rax,[rbx+TF_TMP+328]
    shl rax,3
    add rax,[rbx+TF_TAG]
    mov [rsp+96],rax                ; noeud ptr
    mov ecx,[rsp+104]
    cmp [rax+4],ecx
    jae .nodewhile
    mov [rax+4],ecx
.nodewhile:
    cmp dword [rax],-1
    jne .nodeknown
    mov eax,[rax+4]
    cmp rax,[rbx+TF_TMP+352]
    jae .nodeknown
    call Jp2HdrBit
    mov rcx,[rsp+96]
    test eax,eax
    jz .nodeinc
    mov eax,[rcx+4]
    mov [rcx],eax
    jmp .nodeknown
.nodeinc:
    inc dword [rcx+4]
    mov rax,rcx
    jmp .nodewhile
.nodeknown:
    mov rax,[rsp+96]
    mov eax,[rax+4]
    cmp rax,[rbx+TF_TMP+352]
    jae .unknown
    mov rax,[rsp+96]
    mov eax,[rax]
    cmp eax,-1
    jne .setparent
    mov rax,[rsp+96]
    mov eax,[rax+4]
.setparent:
    mov [rsp+104],rax
    ; si feuille, valeur
    mov rax,[rsp+24]
    inc rax
    cmp rax,[rsp+16]
    jne .levelnext
    mov rax,[rsp+96]
    mov eax,[rax]
    mov [rbx+TF_TMP+360],rax
.levelnext:
    inc qword [rsp+24]
    jmp .levelloop
.known:
    mov eax,1
    jmp .done
.unknown:
    xor eax,eax
.done:
    add rsp,256
    pop rbx
    ret

; Jp2Tier2Passes
Jp2Tier2Passes:
    push rbx
    sub rsp,512
    mov rbx,[r12+JP2_ST_TILECUR]
    mov edx,5
    call Jp2SetStage
    ; contributions scratch : max cblks precinct approx ncblk
    mov rax,[rbx+TF_NCBLK]
    shl rax,5
    add rax,4096
    call Jp2ScratchAlloc
    test rax,rax
    jz .fail
    mov [rsp],rax                   ; contrib ptr
    ; instantane lecteur PPM debut de tuile (restaure avant passe 2)
    mov rax,[r12+JP2_ST_BITPOS]
    mov [rsp+144],rax
    mov rax,[r12+JP2_ST_PPM_PREV]
    mov [rsp+152],rax
    mov rax,[r12+JP2_ST_PPM_CUR]
    mov [rsp+160],rax
    mov rax,[r12+JP2_ST_PPM_LEFT]
    mov [rsp+168],rax
    mov qword [rbx+TF_T2PASS],1
.passloop:
    ; reset tag nodes
    mov qword [rsp+8],0
.taginit:
    mov rax,[rsp+8]
    cmp rax,[rbx+TF_NTAG]
    jae .taginitdone
    shl rax,3
    add rax,[rbx+TF_TAG]
    mov dword [rax],-1
    mov dword [rax+4],0
    inc qword [rsp+8]
    jmp .taginit
.taginitdone:
    ; reset cblks
    mov qword [rsp+8],0
.cblkreset:
    mov rax,[rsp+8]
    cmp rax,[rbx+TF_NCBLK]
    jae .cblkresetdone
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov byte [rax+88],0             ; included
    mov byte [rax+89],3             ; lblock
    mov byte [rax+90],0             ; numpasses
    cmp qword [rbx+TF_T2PASS],1
    jne .cblkresetnext
    mov byte [rax+91],0             ; segcnt
    mov qword [rax+72],0            ; data_len
.cblkresetnext:
    inc qword [rsp+8]
    jmp .cblkreset
.cblkresetdone:
    ; parties de la tuile : liste parties globale, filtrer par tile
    mov qword [rsp+16],0            ; pkt idx
    mov qword [rsp+24],0            ; part idx global
    mov qword [rbx+TF_SOPEXP],0
.partloop:
    mov rax,[rsp+24]
    cmp rax,[r12+JP2_ST_NPARTS]
    jae .partsdone
    imul rax,rax,48
    add rax,[r12+JP2_ST_PARTS]
    mov [rsp+32],rax
    mov rcx,[rbx+TF_TILE]
    cmp [rax],rcx
    jne .partnext
    mov rcx,[rax+8]
    mov [rbx+TF_BODYPOS],rcx
    mov rcx,[rax+16]
    mov [rbx+TF_BODYEND],rcx
    ; lecteur PPT partie
    mov qword [rsp+40],0            ; ppt reader pos
    mov qword [rsp+48],0            ; ppt prev
    mov qword [rsp+56],0            ; ppt cur
    mov qword [rsp+64],0            ; ppt left
.pktloop:
    mov rax,[rbx+TF_BODYPOS]
    cmp rax,[rbx+TF_BODYEND]
    jae .partdone
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jae .partdone
    shl rax,6
    add rax,[rbx+TF_PKT]
    mov [rsp+72],rax                ; pkt ptr
    inc qword [rsp+16]
    ; SOP
    test qword [rbx+TF_SCOD],2
    jz .nosop
    mov rax,[rbx+TF_BODYPOS]
    add rax,6
    cmp rax,[rbx+TF_BODYEND]
    ja .bad
    mov rcx,[r12+JP2_ST_CS]
    add rcx,[rbx+TF_BODYPOS]
    cmp byte [rcx],0xFF
    jne .bad
    cmp byte [rcx+1],0x91
    jne .bad
    add qword [rbx+TF_BODYPOS],6
    inc qword [rbx+TF_SOPEXP]
.nosop:
    ; lecteur en-tete
    cmp qword [r12+JP2_ST_PPM_LEN],0
    jne .ppmreader
    mov rax,[rsp+32]
    cmp qword [rax+32],0
    jne .pptreader
    ; inline
    mov rax,[r12+JP2_ST_CS]
    add rax,[rbx+TF_BODYPOS]
    mov [rbx+TF_TMP+HR_PTR],rax
    mov rax,[rbx+TF_BODYEND]
    sub rax,[rbx+TF_BODYPOS]
    mov [rbx+TF_TMP+HR_LEN],rax
    mov qword [rbx+TF_TMP+HR_POS],0
    mov qword [rbx+TF_TMP+HR_PREV],0
    mov qword [rbx+TF_TMP+HR_CUR],0
    mov qword [rbx+TF_TMP+HR_LEFT],0
    mov qword [rbx+TF_TMP+HR_OVER],0
    mov qword [rbx+TF_HDRMODE],0
    jmp .hdrparse
.ppmreader:
    mov rax,[r12+JP2_ST_PPM]
    mov [rbx+TF_TMP+HR_PTR],rax
    mov rax,[r12+JP2_ST_PPM_LEN]
    mov [rbx+TF_TMP+HR_LEN],rax
    mov rax,[r12+JP2_ST_BITPOS]
    mov [rbx+TF_TMP+HR_POS],rax
    mov rax,[r12+JP2_ST_PPM_PREV]
    mov [rbx+TF_TMP+HR_PREV],rax
    mov rax,[r12+JP2_ST_PPM_CUR]
    mov [rbx+TF_TMP+HR_CUR],rax
    mov rax,[r12+JP2_ST_PPM_LEFT]
    mov [rbx+TF_TMP+HR_LEFT],rax
    mov qword [rbx+TF_TMP+HR_OVER],0
    mov qword [rbx+TF_HDRMODE],1
    jmp .hdrparse
.pptreader:
    mov rax,[r12+JP2_ST_PPT]
    mov rcx,[rsp+32]
    add rax,[rcx+24]
    mov [rbx+TF_TMP+HR_PTR],rax
    mov rax,[rsp+32]
    mov rax,[rax+32]
    mov [rbx+TF_TMP+HR_LEN],rax
    mov rax,[rsp+40]
    mov [rbx+TF_TMP+HR_POS],rax
    mov rax,[rsp+48]
    mov [rbx+TF_TMP+HR_PREV],rax
    mov rax,[rsp+56]
    mov [rbx+TF_TMP+HR_CUR],rax
    mov rax,[rsp+64]
    mov [rbx+TF_TMP+HR_LEFT],rax
    mov qword [rbx+TF_TMP+HR_OVER],0
    mov qword [rbx+TF_HDRMODE],2
.hdrparse:
    mov qword [rsp+80],0            ; ncontrib
    call Jp2HdrBit
    test eax,eax
    jz .hdrempty
    mov rax,[rsp+72]
    mov [rbx+TF_TMP+384],rax
    mov rax,[rsp]
    mov [rbx+TF_TMP+376],rax
    call Jp2PacketHeader
    test eax,eax
    jz .fail
    mov rax,[rbx+TF_TMP+368]
    mov [rsp+80],rax
.hdrempty:
    cmp qword [rbx+TF_TMP+HR_OVER],2
    ja .bad
    ; sauvegarder lecteur
    cmp qword [rbx+TF_HDRMODE],0
    je .inlineadvance
    ; PPM/PPT : chaque en-tete de paquet est aligne octet dans Ippm/Ippt
    mov qword [rbx+TF_TMP+HR_LEFT],0
    cmp qword [rbx+TF_HDRMODE],1
    je .ppmsave
    mov rax,[rbx+TF_TMP+HR_POS]
    mov [rsp+40],rax
    mov rax,[rbx+TF_TMP+HR_PREV]
    mov [rsp+48],rax
    mov rax,[rbx+TF_TMP+HR_CUR]
    mov [rsp+56],rax
    mov rax,[rbx+TF_TMP+HR_LEFT]
    mov [rsp+64],rax
    jmp .eph
.ppmsave:
    mov rax,[rbx+TF_TMP+HR_POS]
    mov [r12+JP2_ST_BITPOS],rax
    mov rax,[rbx+TF_TMP+HR_PREV]
    mov [r12+JP2_ST_PPM_PREV],rax
    mov rax,[rbx+TF_TMP+HR_CUR]
    mov [r12+JP2_ST_PPM_CUR],rax
    mov rax,[rbx+TF_TMP+HR_LEFT]
    mov [r12+JP2_ST_PPM_LEFT],rax
    jmp .eph
.inlineadvance:
    mov rax,[rbx+TF_TMP+HR_POS]
    add [rbx+TF_BODYPOS],rax
.eph:
    test qword [rbx+TF_SCOD],4
    jz .noeph
    mov rax,[rbx+TF_BODYPOS]
    add rax,2
    cmp rax,[rbx+TF_BODYEND]
    ja .bad
    mov rcx,[r12+JP2_ST_CS]
    add rcx,[rbx+TF_BODYPOS]
    cmp byte [rcx],0xFF
    jne .bad
    cmp byte [rcx+1],0x92
    jne .bad
    add qword [rbx+TF_BODYPOS],2
.noeph:
    ; corps contributions
    mov qword [rsp+88],0
.bodyloop:
    mov rax,[rsp+88]
    cmp rax,[rsp+80]
    jae .bodydone
    shl rax,5
    add rax,[rsp]
    mov [rsp+96],rax                ; contrib
    mov rcx,[rax+16]                ; total len
    mov rax,[rbx+TF_BODYPOS]
    add rax,rcx
    cmp rax,[rbx+TF_BODYEND]
    ja .bad
    cmp qword [rbx+TF_T2PASS],2
    jne .bodyskip
    ; copier si resolution cible
    mov rax,[rsp+96]
    mov rax,[rax]                   ; cblk idx
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov [rsp+104],rax
    mov rcx,[rax+32]                ; comp
    imul rcx,rcx,33
    shl rcx,6
    add rcx,[rbx+TF_COMPR]
    mov rcx,[rcx+48]                ; target
    cmp [rax+40],rcx
    ja .bodyskip
    mov rcx,[rax+64]                ; data cursor
    add rcx,[rbx+TF_SEGDATA]
    mov rdx,[r12+JP2_ST_CS]
    add rdx,[rbx+TF_BODYPOS]
    mov rax,[rsp+96]
    mov r8,[rax+16]
    call Jp2Copy
    mov rax,[rsp+104]
    mov rcx,[rsp+96]
    mov rcx,[rcx+16]
    add [rax+64],rcx
.bodyskip:
    mov rax,[rsp+96]
    mov rax,[rax+16]
    add [rbx+TF_BODYPOS],rax
    inc qword [rsp+88]
    jmp .bodyloop
.bodydone:
    ; budget paquet
    mov rdx,64
    call Jp2Charge
    test eax,eax
    jz .fail
    jmp .pktloop
.partdone:
    ; bourrage zero tolere en fin de partie
    mov rax,[rbx+TF_BODYPOS]
.padloop:
    cmp rax,[rbx+TF_BODYEND]
    jae .padok
    mov rcx,[r12+JP2_ST_CS]
    cmp byte [rcx+rax],0
    jne .bad
    inc rax
    jmp .padloop
.padok:
.partnext:
    inc qword [rsp+24]
    jmp .partloop
.partsdone:
    mov rax,[rsp+16]
    cmp rax,[rbx+TF_NPKT]
    jne .bad
    cmp qword [rbx+TF_T2PASS],2
    je .passesdone
    ; prefix data offsets + seg offsets
    mov qword [rsp+8],0             ; cblk idx
    mov qword [rsp+104],0           ; data cursor
.prefixloop:
    mov rax,[rsp+8]
    cmp rax,[rbx+TF_NCBLK]
    jae .prefixdone
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov rcx,[rsp+104]
    mov [rax+64],rcx
    add rcx,[rax+72]
    mov [rsp+104],rcx
    ; seg offsets
    movzx ecx,byte [rax+91]
    mov [rsp+112],rcx
    mov ecx,[rax+92]
    mov [rsp+120],rcx               ; seg_first
    mov rcx,[rax+64]
    mov [rsp+128],rcx               ; seg cursor
    mov qword [rsp+136],0
.segoffloop:
    mov rax,[rsp+136]
    cmp rax,[rsp+112]
    jae .segoffdone
    add rax,[rsp+120]
    shl rax,5
    add rax,[rbx+TF_SEG]
    mov rcx,[rsp+128]
    mov [rax],rcx
    add rcx,[rax+8]
    mov [rsp+128],rcx
    inc qword [rsp+136]
    jmp .segoffloop
.segoffdone:
    inc qword [rsp+8]
    jmp .prefixloop
.prefixdone:
    mov rax,[rsp+144]
    mov [r12+JP2_ST_BITPOS],rax
    mov rax,[rsp+152]
    mov [r12+JP2_ST_PPM_PREV],rax
    mov rax,[rsp+160]
    mov [r12+JP2_ST_PPM_CUR],rax
    mov rax,[rsp+168]
    mov [r12+JP2_ST_PPM_LEFT],rax
    mov qword [rbx+TF_T2PASS],2
    jmp .passloop
.passesdone:
    mov eax,1
    jmp .done
.bad:
    mov edx,5
    xor ecx,ecx
    call Jp2Fail
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,512
    pop rbx
    ret

; Jp2PacketHeader : TF_TMP+384 pkt, +376 contrib ptr -> TF_TMP+368 ncontrib
Jp2PacketHeader:
    push rbx
    sub rsp,512
    mov rbx,[r12+JP2_ST_TILECUR]
    mov qword [rbx+TF_TMP+368],0
    mov rax,[rbx+TF_TMP+384]
    mov [rsp],rax                   ; pkt
    mov rcx,[rax+24]
    shl rcx,6
    add rcx,[rbx+TF_PREC]
    mov [rsp+8],rcx                 ; prec ptr
    mov qword [rsp+16],0            ; band slot
.bandloop:
    mov rax,[rsp+8]
    mov rax,[rax+56]
    cmp [rsp+16],rax
    jae .banddone
    mov rax,[rsp+8]
    mov rax,[rax+48]
    add rax,[rsp+16]
    mov [rsp+24],rax                ; pb idx
    imul rax,rax,96
    add rax,[rbx+TF_PB]
    mov [rsp+32],rax                ; pb ptr
    mov qword [rsp+40],0            ; cblk in pb
.cblkloop:
    mov rax,[rsp+32]
    mov rax,[rax+24]
    cmp [rsp+40],rax
    jae .cblkdone
    mov rax,[rsp+32]
    mov rax,[rax+16]
    add rax,[rsp+40]
    mov [rsp+48],rax                ; cblk idx
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov [rsp+56],rax                ; cblk ptr
    mov qword [rsp+64],0            ; included this packet
    cmp byte [rax+88],0
    je .tagincl
    call Jp2HdrBit
    mov [rsp+64],rax
    jmp .incldone
.tagincl:
    ; gx,gy
    call Jp2CblkGridPos             ; rsp+56 cblk, rsp+32 pb -> TF_TMP+336/344
    mov rax,[rsp+32]
    mov [rbx+TF_TMP+320],rax
    mov rax,[rsp+32]
    mov rax,[rax+64]
    mov [rbx+TF_TMP+328],rax
    mov rax,[rsp]
    mov rax,[rax+16]
    inc rax
    mov [rbx+TF_TMP+352],rax
    call Jp2TagDecode
    test eax,eax
    jz .incldone
    mov qword [rsp+64],1
    mov rax,[rsp+56]
    mov byte [rax+88],1
    ; zbp tag
    mov rax,[rsp+32]
    mov [rbx+TF_TMP+320],rax
    mov rax,[rsp+32]
    mov rax,[rax+72]
    mov [rbx+TF_TMP+328],rax
    mov qword [rbx+TF_TMP+352],1000
    call Jp2TagDecode
    mov rax,[rbx+TF_TMP+360]
    mov rcx,[rsp+56]
    mov [rcx+80],rax                ; zbp
.incldone:
    cmp qword [rsp+64],0
    je .cblknext
    call Jp2GetNumpasses
    mov [rsp+72],rax                ; numpasses
.lblockloop:
    call Jp2HdrBit
    test eax,eax
    jz .lblockdone
    mov rax,[rsp+56]
    inc byte [rax+89]
    cmp byte [rax+89],40
    ja .bad
    jmp .lblockloop
.lblockdone:
    ; segments : splits + longueurs, enregistrement passe1
    mov rax,[rsp+56]
    movzx eax,byte [rax+90]
    mov [rsp+80],rax                ; already passes
    mov qword [rsp+88],0            ; done in contrib
    mov qword [rsp+96],0            ; total len
.segloop:
    mov rax,[rsp+88]
    cmp rax,[rsp+72]
    jae .segdone
    ; split passes
    mov rax,[rsp+56]
    mov rcx,[rax+32]
    shl rcx,9
    add rcx,[rbx+TF_PARAMS]
    mov rcx,[rcx+JP2_CP_STYLE]
    mov [rsp+104],rcx               ; style
    test rcx,4
    jnz .split1
    test rcx,1
    jz .splitall
    mov rax,[rsp+80]
    add rax,[rsp+88]                ; p
    cmp rax,10
    jae .lazyafter
    mov rcx,10
    sub rcx,rax
    jmp .splittake
.lazyafter:
    mov rax,[rsp+80]
    add rax,[rsp+88]
    xor edx,edx
    mov rcx,3
    div rcx
    cmp rdx,0
    je .split1
    cmp rdx,1
    je .split2
    jmp .split1
.split2:
    mov rcx,2
    jmp .splittake
.split1:
    mov rcx,1
    jmp .splittake
.splitall:
    mov rcx,[rsp+72]
    sub rcx,[rsp+88]
.splittake:
    mov rax,[rsp+72]
    sub rax,[rsp+88]
    cmp rcx,rax
    jbe .splitok
    mov rcx,rax
.splitok:
    mov [rsp+112],rcx               ; split passes
    ; longueur : bits = lblock + floor(log2(split))
    mov rax,rcx
    xor ecx,ecx
.logloop:
    cmp rax,1
    jbe .logdone
    shr rax,1
    inc rcx
    jmp .logloop
.logdone:
    mov rax,[rsp+56]
    movzx eax,byte [rax+89]
    add rax,rcx
    call Jp2HdrBits
    mov [rsp+120],rax               ; seg len
    add [rsp+96],rax
    cmp qword [rbx+TF_T2PASS],1
    jne .segrecorddone
    call Jp2RecordSegment           ; rsp champs
    test eax,eax
    jz .fail
.segrecorddone:
    mov rax,[rsp+112]
    add [rsp+88],rax
    jmp .segloop
.segdone:
    ; contrib entry
    mov rax,[rbx+TF_TMP+368]
    shl rax,5
    add rax,[rbx+TF_TMP+376]
    mov rcx,[rsp+48]
    mov [rax],rcx
    mov rcx,[rsp+72]
    mov [rax+8],rcx
    mov rcx,[rsp+96]
    mov [rax+16],rcx
    mov qword [rax+24],0
    inc qword [rbx+TF_TMP+368]
    mov rax,[rsp+56]
    mov rcx,[rsp+72]
    add [rax+90],cl                 ; numpasses total (byte, max 164+)
    cmp qword [rbx+TF_T2PASS],1
    jne .cblknext
    mov rcx,[rsp+96]
    add [rax+72],rcx                ; data_len
.cblknext:
    inc qword [rsp+40]
    jmp .cblkloop
.cblkdone:
    inc qword [rsp+16]
    jmp .bandloop
.banddone:
    mov eax,1
    jmp .done
.bad:
    mov edx,5
    xor ecx,ecx
    call Jp2Fail
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,512
    pop rbx
    ret

; Jp2CblkGridPos : cadre appelant PacketHeader [rsp+56]=cblk [rsp+32]=pb
; Ici pile : ret, push rbx, sub64 ; cadre appelant a rsp+8+64+512?
; PacketHeader : push rbx, sub rsp,512, call -> [rsp]=ret,
; appelant rsp = rsp+8, ses champs a [rsp+8+56] etc.
Jp2CblkGridPos:
    push rbx
    sub rsp,128
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rsp+16+128+56]
    mov [rsp],rax                   ; cblk ptr
    mov rax,[rsp+16+128+32]
    mov [rsp+8],rax                 ; pb ptr
    ; cbw/cbh exp : param + precinct byte
    mov rax,[rsp]
    mov rcx,[rax+32]
    shl rcx,9
    add rcx,[rbx+TF_PARAMS]
    mov [rsp+16],rcx                ; param
    mov rax,[rsp]
    mov rcx,[rax+40]
    mov rax,[rsp+16]
    movzx eax,byte [rax+JP2_CP_PREC+rcx]
    mov [rsp+24],rax
    and rax,15
    mov [rsp+32],rax                ; ppx
    mov rax,[rsp+24]
    shr rax,4
    mov [rsp+40],rax                ; ppy
    mov rax,[rsp+16]
    mov rax,[rax+JP2_CP_CBW]
    mov rcx,[rsp+32]
    mov rdx,[rsp]
    cmp qword [rdx+40],0
    je .cbwok
    dec rcx
.cbwok:
    test rcx,rcx
    jns .cbwpos
    xor ecx,ecx
.cbwpos:
    cmp rax,rcx
    jbe .cbwstore
    mov rax,rcx
.cbwstore:
    mov [rsp+48],rax                ; cbwexp
    mov rax,[rsp+16]
    mov rax,[rax+JP2_CP_CBH]
    mov rcx,[rsp+40]
    mov rdx,[rsp]
    cmp qword [rdx+40],0
    je .cbhok
    dec rcx
.cbhok:
    test rcx,rcx
    jns .cbhpos
    xor ecx,ecx
.cbhpos:
    cmp rax,rcx
    jbe .cbhstore
    mov rax,rcx
.cbhstore:
    mov [rsp+56],rax                ; cbhexp
    mov rax,[rsp]
    mov rax,[rax]                   ; x0
    mov rcx,[rsp+48]
    sar rax,cl
    mov rcx,[rsp+8]
    sub rax,[rcx+48]                ; gx0
    mov [rbx+TF_TMP+336],rax
    mov rax,[rsp]
    mov rax,[rax+8]                 ; y0
    mov rcx,[rsp+56]
    sar rax,cl
    mov rcx,[rsp+8]
    sub rax,[rcx+56]                ; gy0
    mov [rbx+TF_TMP+344],rax
    add rsp,128
    pop rbx
    ret

; Jp2GetNumpasses -> rax
Jp2GetNumpasses:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    call Jp2HdrBit
    test eax,eax
    jnz .b2
    mov eax,1
    jmp .done
.b2:
    call Jp2HdrBit
    test eax,eax
    jnz .b3
    mov eax,2
    jmp .done
.b3:
    mov eax,2
    call Jp2HdrBits
    cmp rax,3
    je .b4
    add rax,3
    jmp .done
.b4:
    mov eax,5
    call Jp2HdrBits
    cmp rax,31
    je .b5
    add rax,6
    jmp .done
.b5:
    mov eax,7
    call Jp2HdrBits
    add rax,37
.done:
    add rsp,64
    pop rbx
    ret

; Jp2RecordSegment : cadre PacketHeader champs rsp+56 cblk, +80 already,
; +88 done, +104 style, +112 split, +120 len. Fusion logique.
Jp2RecordSegment:
    push rbx
    sub rsp,128
    mov rbx,[r12+JP2_ST_TILECUR]
    ; acces cadre appelant : [rsp+8+128+X]
    mov rax,[rsp+16+128+56]
    mov [rsp],rax                   ; cblk
    movzx eax,byte [rax+91]
    mov [rsp+8],rax                 ; segcnt
    mov qword [rsp+16],1            ; new_seg
    cmp qword [rsp+8],0
    je .decide_done
    mov rax,[rsp+16+128+104]
    test rax,4
    jnz .decide_done
    test rax,1
    jz .merge
    mov rax,[rsp+16+128+80]
    add rax,[rsp+16+128+88]          ; p = passes_total avant split
    cmp rax,10
    je .decide_done
    jb .merge
    xor edx,edx
    mov rcx,3
    div rcx
    cmp rdx,2
    je .merge
    jmp .decide_done
.merge:
    mov qword [rsp+16],0
.decide_done:
    cmp qword [rsp+16],0
    je .domerge
    ; nouveau segment si place
    mov rax,[rsp]
    movzx ecx,byte [rax+91]
    cmp ecx,127
    jae .bad
    mov ecx,[rax+92]
    add rcx,[rsp+8]
    shl rcx,5
    add rcx,[rbx+TF_SEG]
    mov qword [rcx],0
    mov rax,[rsp+16+128+120]
    mov [rcx+8],rax
    mov rax,[rsp+16+128+112]
    mov [rcx+16],rax
    mov qword [rcx+24],0
    mov rax,[rsp]
    inc byte [rax+91]
    jmp .ok
.domerge:
    mov rax,[rsp]
    mov ecx,[rax+92]
    add rcx,[rsp+8]
    dec rcx
    shl rcx,5
    add rcx,[rbx+TF_SEG]
    mov rax,[rsp+16+128+120]
    add [rcx+8],rax
    mov rax,[rsp+16+128+112]
    add [rcx+16],rax
.ok:
    mov eax,1
    jmp .done
.bad:
    mov edx,5
    xor ecx,ecx
    call Jp2Fail
.done:
    add rsp,128
    pop rbx
    ret

; ---------------------------------------------------------------- tier1
; Etat tier1 scratch TF_T1 (128 Kio) :
; +0 mag int32[4096], +16384 sign u8[4096], +20480 sig, +24576 visited,
; +28672 refined, +32768 MQ ctx 19*8 (state,mps), +33024 MQ A/C/CT/bp,
; +40960 raw reader, +49152 cblk courant champs
%define T1_MAG 0
%define T1_SIGN 16384
%define T1_SIG 20480
%define T1_VIS 24576
%define T1_REF 28672
%define T1_CTX 32768
%define T1_MQ 33024     ; A,C,CT,bp,data,len,rawflag,segdata ptr
%define T1_RECON 36864
%define T1_CUR 40960    ; cblk,w,h,band,style,numbps,total,pass,bp,ptype

; Jp2Tier1All
Jp2Tier1All:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov edx,6
    call Jp2SetStage
    mov qword [rsp],0
.cblkloop:
    mov rax,[rsp]
    cmp rax,[rbx+TF_NCBLK]
    jae .done
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov [rsp+8],rax
    mov rcx,[rax+32]
    imul rcx,rcx,33
    shl rcx,6
    add rcx,[rbx+TF_COMPR]
    mov rcx,[rcx+48]
    cmp [rax+40],rcx
    ja .next
    cmp byte [rax+90],0
    je .next
    mov rax,[rsp]
    call Jp2Tier1Cblk
    test eax,eax
    jz .fail
    mov rdx,2048
    call Jp2Charge
    test eax,eax
    jz .fail
.next:
    inc qword [rsp]
    jmp .cblkloop
.done:
    mov eax,1
    jmp .done2
.fail:
    xor eax,eax
.done2:
    add rsp,256
    pop rbx
    ret

; Jp2MqByte(rax=index) -> eax octet ou FF, rbx=cadre, MQ data a T1_MQ+32/40
Jp2MqByte:
    mov rcx,[rbx+TF_T1]
    cmp rax,[rcx+T1_MQ+40]
    jae .ff
    mov rcx,[rcx+T1_MQ+32]
    movzx eax,byte [rcx+rax]
    ret
.ff:
    mov eax,0xFF
    ret

; Jp2MqBytein rbx=cadre
Jp2MqBytein:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_T1]
    lea rax,[rax+T1_MQ]
    mov [rsp],rax                   ; mq ptr
    mov rax,[rax+24]                ; bp
    call Jp2MqByte
    cmp eax,0xFF
    je .ff
    mov rax,[rsp]
    inc qword [rax+24]
    mov rax,[rax+24]
    call Jp2MqByte
    mov rcx,[rsp]
    shl rax,8
    add [rcx+8],rax                 ; C
    mov qword [rcx+16],8            ; CT
    jmp .done
.ff:
    mov rax,[rsp]
    mov rax,[rax+24]
    inc rax
    call Jp2MqByte
    cmp eax,0x8F
    ja .marker
    mov rcx,[rsp]
    inc qword [rcx+24]
    mov rax,[rcx+24]
    call Jp2MqByte
    mov rcx,[rsp]
    shl rax,9
    add [rcx+8],rax
    mov qword [rcx+16],7
    jmp .done
.marker:
    mov rcx,[rsp]
    add qword [rcx+8],0xFF00
    mov qword [rcx+16],8
.done:
    mov rax,[rsp]
    mov ecx,0xFFFFFFFF
    and [rax+8],rcx
    add rsp,64
    pop rbx
    ret

; Jp2MqRenorm
Jp2MqRenorm:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_T1]
    lea rax,[rax+T1_MQ]
    mov [rsp],rax
.loop:
    cmp qword [rax+16],0
    jne .shift
    call Jp2MqBytein
    mov rax,[rsp]
.shift:
    shl qword [rax],1
    and qword [rax],0xFFFF
    shl qword [rax+8],1
    mov ecx,0xFFFFFFFF
    and [rax+8],rcx
    dec qword [rax+16]
    test qword [rax],0x8000
    jz .loop
    add rsp,64
    pop rbx
    ret

; Jp2MqResetCtx
Jp2MqResetCtx:
    push rbx
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_T1]
    lea rcx,[rax+T1_CTX]
    mov edx,152
    call Jp2Zero
    mov rax,[rbx+TF_T1]
    mov qword [rax+T1_CTX],4
    mov qword [rax+T1_CTX+17*8],3
    mov qword [rax+T1_CTX+18*8],46
    pop rbx
    ret

; Jp2MqInit(rax=data, rcx=len)
Jp2MqInit:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov [rsp+8],rcx
    mov rax,[rbx+TF_T1]
    lea rax,[rax+T1_MQ]
    mov [rsp+16],rax
    mov rcx,[rsp]
    mov [rax+32],rcx
    mov rcx,[rsp+8]
    mov [rax+40],rcx
    mov qword [rax+24],0            ; bp
    xor eax,eax
    call Jp2MqByte
    shl rax,16
    mov rcx,[rsp+16]
    mov [rcx+8],rax                 ; C
    mov qword [rcx+16],0            ; CT
    call Jp2MqBytein
    mov rax,[rsp+16]
    shl qword [rax+8],7
    mov ecx,0xFFFFFFFF
    and [rax+8],rcx
    sub qword [rax+16],7
    mov qword [rax],0x8000          ; A
    call Jp2MqResetCtx
    add rsp,64
    pop rbx
    ret

; Jp2MqDecode(rax=ctx) -> eax bit (version registres, renorm/bytein inline)
Jp2MqDecode:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov r8,[rbx+TF_T1]
    lea r9,[r8+T1_MQ]
    lea r10,[r8+T1_CTX]
    lea r10,[r10+rax*8]
    mov eax,[r10]
    mov edx,[r10+4]
    mov [rsp],rdx                   ; mps
    lea r11,[rel Jp2MqStates]
    lea r11,[r11+rax*8]
    movzx ecx,word [r11]            ; qe
    movzx eax,byte [r11+2]
    mov [rsp+8],rax                 ; nmps
    movzx eax,byte [r11+3]
    mov [rsp+16],rax                ; nlps
    movzx eax,byte [r11+4]
    mov [rsp+24],rax                ; switch
    mov rax,[r9]
    sub rax,rcx
    mov [r9],rax                    ; A
    mov rdx,[r9+8]
    shr rdx,16
    cmp rdx,rcx
    jae .upper
    ; branche basse : A=qe
    cmp rax,rcx
    mov [r9],rcx
    jae .lps
    mov rax,[rsp]
    mov [rsp+32],rax
    mov rax,[rsp+8]
    mov [r10],eax
    jmp .renorm
.lps:
    mov rax,[rsp]
    xor rax,1
    mov [rsp+32],rax
    cmp qword [rsp+24],0
    je .lpsstate
    xor dword [r10+4],1
.lpsstate:
    mov rax,[rsp+16]
    mov [r10],eax
    jmp .renorm
.upper:
    mov rax,rcx
    shl rax,16
    sub [r9+8],rax
    mov eax,0xFFFFFFFF
    and [r9+8],rax
    test qword [r9],0x8000
    jz .mpsx
    mov rax,[rsp]
    jmp .done
.mpsx:
    cmp qword [r9],rcx
    jae .mps
    mov rax,[rsp]
    xor rax,1
    mov [rsp+32],rax
    cmp qword [rsp+24],0
    je .mpslpsstate
    xor dword [r10+4],1
.mpslpsstate:
    mov rax,[rsp+16]
    mov [r10],eax
    jmp .renorm
.mps:
    mov rax,[rsp]
    mov [rsp+32],rax
    mov rax,[rsp+8]
    mov [r10],eax
.renorm:
    cmp qword [r9+16],0
    jne .shift
    ; bytein inline
    mov rax,[r9+24]
    cmp rax,[r9+40]
    jae .bff
    mov rdx,[r9+32]
    movzx eax,byte [rdx+rax]
    jmp .bhave
.bff:
    mov eax,0xFF
.bhave:
    cmp eax,0xFF
    je .bff2
    inc qword [r9+24]
    mov rax,[r9+24]
    cmp rax,[r9+40]
    jae .bff3
    mov rdx,[r9+32]
    movzx eax,byte [rdx+rax]
    jmp .badd8
.bff3:
    mov eax,0xFF
.badd8:
    shl rax,8
    add [r9+8],rax
    mov qword [r9+16],8
    jmp .bmask
.bff2:
    mov rax,[r9+24]
    inc rax
    cmp rax,[r9+40]
    jae .bnextff
    mov rdx,[r9+32]
    movzx eax,byte [rdx+rax]
    jmp .bnext
.bnextff:
    mov eax,0xFF
.bnext:
    cmp eax,0x8F
    ja .bmarker
    inc qword [r9+24]
    mov rax,[r9+24]
    cmp rax,[r9+40]
    jae .bff4
    mov rdx,[r9+32]
    movzx eax,byte [rdx+rax]
    jmp .badd9
.bff4:
    mov eax,0xFF
.badd9:
    shl rax,9
    add [r9+8],rax
    mov qword [r9+16],7
    jmp .bmask
.bmarker:
    add qword [r9+8],0xFF00
    mov qword [r9+16],8
.bmask:
    mov eax,0xFFFFFFFF
    and [r9+8],rax
.shift:
    shl qword [r9],1
    and qword [r9],0xFFFF
    shl qword [r9+8],1
    mov eax,0xFFFFFFFF
    and [r9+8],rax
    dec qword [r9+16]
    test qword [r9],0x8000
    jz .renorm
    mov rax,[rsp+32]
.done:
    add rsp,64
    pop rbx
    ret

; Raw bits : champs MQ+48 pos, +56 prev, +64 cur, +72 left ; data +32/40
Jp2RawInit:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov [rsp+8],rcx
    mov rax,[rbx+TF_T1]
    lea rax,[rax+T1_MQ]
    mov rcx,[rsp]
    mov [rax+32],rcx
    mov rcx,[rsp+8]
    mov [rax+40],rcx
    mov qword [rax+48],0
    mov qword [rax+56],0
    mov qword [rax+64],0
    mov qword [rax+72],0
    add rsp,64
    pop rbx
    ret

Jp2RawBit:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_T1]
    lea rax,[rax+T1_MQ]
    mov [rsp],rax
    cmp qword [rax+72],0
    jne .have
    mov rax,[rsp]
    mov rax,[rax+48]
    cmp rax,[rsp]
    ; comparaison fausse volontairement remplacee ci-dessous
    mov rax,[rsp]
    mov rcx,[rax+48]
    cmp rcx,[rax+40]
    jae .over
    mov rdx,[rax+32]
    movzx ecx,byte [rdx+rcx]
    inc qword [rax+48]
    cmp qword [rax+56],0xFF
    je .stuffed
    mov [rax+64],rcx
    mov qword [rax+72],8
    jmp .prev
.stuffed:
    and rcx,0x7F
    mov [rax+64],rcx
    mov qword [rax+72],7
.prev:
    mov rax,[rsp]
    mov rcx,[rax+48]
    dec rcx
    mov rdx,[rax+32]
    movzx ecx,byte [rdx+rcx]
    mov [rax+56],rcx
.have:
    mov rax,[rsp]
    dec qword [rax+72]
    mov rcx,[rax+72]
    mov rax,[rax+64]
    shr rax,cl
    and eax,1
    jmp .done
.over:
    mov eax,1
.done:
    add rsp,64
    pop rbx
    ret

; Jp2DecBit(rax=ctx) -> eax ; raw si T1_MQ+80 !=0
Jp2DecBit:
    push rbx
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rcx,[rbx+TF_T1]
    cmp qword [rcx+T1_MQ+80],0
    jne .raw
    pop rbx
    jmp Jp2MqDecode
.raw:
    pop rbx
    jmp Jp2RawBit

; Jp2Neighbors(rax=x, rcx=y) -> TF_TMP+392 hc,+400 vc,+408 dc,+416 hs,+424 vs
; Version rapide deroulee. Champs T1_CUR : +8 w,+16 h,+32 style
Jp2Neighbors:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov [rsp+8],rcx
    mov r8,[rbx+TF_T1]
    mov rax,[r8+T1_CUR+8]
    mov [rsp+16],rax
    mov rax,[r8+T1_CUR+16]
    mov [rsp+24],rax
    mov rax,[rsp+8]
    imul rax,[rsp+16]
    add rax,[rsp]
    mov [rsp+32],rax
    mov qword [rsp+40],0
    test qword [r8+T1_CUR+32],8
    jz .vscdone
    mov rax,[rsp+8]
    and rax,3
    cmp rax,3
    jne .vscdone
    mov qword [rsp+40],1
.vscdone:
    mov qword [rbx+TF_TMP+392],0
    mov qword [rbx+TF_TMP+400],0
    mov qword [rbx+TF_TMP+408],0
    mov qword [rbx+TF_TMP+416],0
    mov qword [rbx+TF_TMP+424],0
    cmp qword [rsp],0
    je .nn0
    cmp qword [rsp+8],0
    je .nn0
    mov rdx,[rsp+32]
    sub rdx,[rsp+16]
    dec rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn0
    inc qword [rbx+TF_TMP+408]
.nn0:
    cmp qword [rsp+8],0
    je .nn1
    mov rdx,[rsp+32]
    sub rdx,[rsp+16]
    cmp byte [r8+T1_SIG+rdx],0
    je .nn1
    inc qword [rbx+TF_TMP+400]
    cmp byte [r8+T1_SIGN+rdx],0
    jne .nneg1
    inc qword [rbx+TF_TMP+424]
    jmp .nn1
.nneg1:
    dec qword [rbx+TF_TMP+424]
.nn1:
    mov rax,[rsp]
    inc rax
    cmp rax,[rsp+16]
    jae .nn2
    cmp qword [rsp+8],0
    je .nn2
    mov rdx,[rsp+32]
    sub rdx,[rsp+16]
    inc rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn2
    inc qword [rbx+TF_TMP+408]
.nn2:
    cmp qword [rsp],0
    je .nn3
    mov rdx,[rsp+32]
    dec rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn3
    inc qword [rbx+TF_TMP+392]
    cmp byte [r8+T1_SIGN+rdx],0
    jne .nneg3
    inc qword [rbx+TF_TMP+416]
    jmp .nn3
.nneg3:
    dec qword [rbx+TF_TMP+416]
.nn3:
    mov rax,[rsp]
    inc rax
    cmp rax,[rsp+16]
    jae .nn4
    mov rdx,[rsp+32]
    inc rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn4
    inc qword [rbx+TF_TMP+392]
    cmp byte [r8+T1_SIGN+rdx],0
    jne .nneg4
    inc qword [rbx+TF_TMP+416]
    jmp .nn4
.nneg4:
    dec qword [rbx+TF_TMP+416]
.nn4:
    cmp qword [rsp],0
    je .nn5
    cmp qword [rsp+40],0
    jne .nn5
    mov rax,[rsp+8]
    inc rax
    cmp rax,[rsp+24]
    jae .nn5
    mov rdx,[rsp+32]
    add rdx,[rsp+16]
    dec rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn5
    inc qword [rbx+TF_TMP+408]
.nn5:
    cmp qword [rsp+40],0
    jne .nn6
    mov rax,[rsp+8]
    inc rax
    cmp rax,[rsp+24]
    jae .nn6
    mov rdx,[rsp+32]
    add rdx,[rsp+16]
    cmp byte [r8+T1_SIG+rdx],0
    je .nn6
    inc qword [rbx+TF_TMP+400]
    cmp byte [r8+T1_SIGN+rdx],0
    jne .nneg6
    inc qword [rbx+TF_TMP+424]
    jmp .nn6
.nneg6:
    dec qword [rbx+TF_TMP+424]
.nn6:
    mov rax,[rsp]
    inc rax
    cmp rax,[rsp+16]
    jae .nn7
    cmp qword [rsp+40],0
    jne .nn7
    mov rax,[rsp+8]
    inc rax
    cmp rax,[rsp+24]
    jae .nn7
    mov rdx,[rsp+32]
    add rdx,[rsp+16]
    inc rdx
    cmp byte [r8+T1_SIG+rdx],0
    je .nn7
    inc qword [rbx+TF_TMP+408]
.nn7:
    add rsp,64
    pop rbx
    ret

; Jp2SigCtx -> eax ctx, depuis TF_TMP+392/400/408 et band T1_CUR+24
Jp2SigCtx:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_TMP+392]
    mov [rsp],rax                   ; h
    mov rax,[rbx+TF_TMP+400]
    mov [rsp+8],rax                 ; v
    mov rax,[rbx+TF_TMP+408]
    mov [rsp+16],rax                ; d
    mov rax,[rbx+TF_T1]
    cmp qword [rax+T1_CUR+24],3
    je .hh
    cmp qword [rax+T1_CUR+24],1
    jne .ll
    mov rax,[rsp]
    mov rcx,[rsp+8]
    mov [rsp],rcx
    mov [rsp+8],rax
.ll:
    cmp qword [rsp],2
    jae .ctx8
    cmp qword [rsp],1
    je .h1
    cmp qword [rsp+8],2
    jae .ctx4
    cmp qword [rsp+8],1
    je .ctx3
    cmp qword [rsp+16],2
    jae .ctx2
    cmp qword [rsp+16],1
    jae .ctx1
    xor eax,eax
    jmp .done
.h1:
    cmp qword [rsp+8],1
    jae .ctx7
    cmp qword [rsp+16],1
    jae .ctx6
    mov eax,5
    jmp .done
.hh:
    cmp qword [rsp+16],3
    jae .ctx8
    cmp qword [rsp+16],2
    je .hhd2
    cmp qword [rsp+16],1
    je .hhd1
    mov rax,[rsp]
    add rax,[rsp+8]
    cmp rax,2
    jae .ctx2
    cmp rax,1
    je .ctx1
    xor eax,eax
    jmp .done
.hhd2:
    mov rax,[rsp]
    add rax,[rsp+8]
    cmp rax,1
    jae .ctx7
    mov eax,6
    jmp .done
.hhd1:
    mov rax,[rsp]
    add rax,[rsp+8]
    cmp rax,2
    jae .ctx5
    cmp rax,1
    je .ctx4
    mov eax,3
    jmp .done
.ctx8:
    mov eax,8
    jmp .done
.ctx7:
    mov eax,7
    jmp .done
.ctx6:
    mov eax,6
    jmp .done
.ctx5:
    mov eax,5
    jmp .done
.ctx4:
    mov eax,4
    jmp .done
.ctx3:
    mov eax,3
    jmp .done
.ctx2:
    mov eax,2
    jmp .done
.ctx1:
    mov eax,1
.done:
    add rsp,64
    pop rbx
    ret

; Jp2DecodeSign(rax=x, rcx=y) -> eax sign
Jp2DecodeSign:
    push rbx
    sub rsp,64
    mov rbx,[r12+JP2_ST_TILECUR]
    call Jp2Neighbors
    mov rax,[rbx+TF_TMP+416]
    cmp rax,1
    jle .hlo
    mov rax,1
.hlo:
    cmp rax,-1
    jge .hok
    mov rax,-1
.hok:
    mov [rsp],rax                   ; H
    mov rax,[rbx+TF_TMP+424]
    cmp rax,1
    jle .vlo
    mov rax,1
.vlo:
    cmp rax,-1
    jge .vok
    mov rax,-1
.vok:
    mov [rsp+8],rax                 ; V
    ; table
    cmp qword [rsp],1
    je .h1
    cmp qword [rsp],0
    je .h0
    ; H=-1
    cmp qword [rsp+8],1
    je .ctx11x1
    cmp qword [rsp+8],0
    je .ctx12x1
    mov eax,13
    mov qword [rsp+16],1
    jmp .decode
.h1:
    cmp qword [rsp+8],1
    je .ctx13x0
    cmp qword [rsp+8],0
    je .ctx12x0
    mov eax,11
    mov qword [rsp+16],0
    jmp .decode
.h0:
    cmp qword [rsp+8],1
    je .ctx10x0
    cmp qword [rsp+8],0
    je .ctx9x0
    mov eax,10
    mov qword [rsp+16],1
    jmp .decode
.ctx13x0:
    mov eax,13
    mov qword [rsp+16],0
    jmp .decode
.ctx12x0:
    mov eax,12
    mov qword [rsp+16],0
    jmp .decode
.ctx11x1:
    mov eax,11
    mov qword [rsp+16],1
    jmp .decode
.ctx12x1:
    mov eax,12
    mov qword [rsp+16],1
    jmp .decode
.ctx10x0:
    mov eax,10
    mov qword [rsp+16],0
    jmp .decode
.ctx9x0:
    mov eax,9
    mov qword [rsp+16],0
.decode:
    call Jp2DecBit
    xor rax,[rsp+16]
    add rsp,64
    pop rbx
    ret

; Jp2Tier1Cblk(rax=cblk idx)
Jp2Tier1Cblk:
    push rbx
    sub rsp,512
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    imul rax,rax,96
    add rax,[rbx+TF_CBLK]
    mov [rsp+8],rax                 ; cblk ptr
    mov rcx,[rbx+TF_T1]
    mov [rcx+T1_CUR],rax
    mov rdx,[rax+16]
    mov [rcx+T1_CUR+8],rdx
    mov rdx,[rax+24]
    mov [rcx+T1_CUR+16],rdx
    mov rdx,[rax+48]
    mov [rcx+T1_CUR+24],rdx
    mov rdx,[rax+32]
    shl rdx,9
    add rdx,[rbx+TF_PARAMS]
    mov [rsp+16],rdx                ; param
    mov rdx,[rdx+JP2_CP_STYLE]
    mov [rcx+T1_CUR+32],rdx
    ; quant
    mov rax,[rsp+8]
    mov rcx,[rax+40]                ; r
    test rcx,rcx
    jz .bandidx0
    dec rcx
    lea rcx,[rcx*2+rcx+1]
    add rcx,[rax+48]
    dec rcx
    jmp .bandidxdone
.bandidx0:
    xor ecx,ecx
.bandidxdone:
    mov [rsp+24],rcx                ; band index
    mov rax,[rsp+16]
    movzx eax,byte [rax+JP2_CP_QEXP+rcx]
    mov [rsp+32],rax                ; exp
    mov rax,[rsp+16]
    movzx eax,word [rax+JP2_CP_QMANT+rcx*2]
    mov [rsp+40],rax                ; mant
    mov rax,[rsp+16]
    mov rax,[rax+JP2_CP_GUARD]
    add rax,[rsp+32]
    dec rax
    mov [rsp+48],rax                ; Mb
    mov rax,[rsp+8]
    sub rax,[rsp+48]
    neg rax
    ; numbps = Mb - zbp
    mov rax,[rsp+48]
    mov rcx,[rsp+8]
    sub rax,[rcx+80]
    mov [rsp+56],rax                ; numbps
    cmp rax,0
    jle .doneok
    cmp rax,38
    ja .bad
    mov rcx,[rbx+TF_T1]
    mov [rcx+T1_CUR+40],rax
    lea rax,[rax*2+rax-2]
    mov [rsp+64],rax                ; maxpasses
    mov rax,[rsp+8]
    movzx eax,byte [rax+90]
    cmp rax,[rsp+64]
    jbe .totalok
    mov rax,[rsp+64]
.totalok:
    mov [rsp+72],rax                ; total passes
    ; zero etat
    mov rax,[rbx+TF_T1]
    lea rcx,[rax+T1_MAG]
    mov edx,16384
    call Jp2Zero
    mov rax,[rbx+TF_T1]
    lea rcx,[rax+T1_SIGN]
    mov edx,16384
    call Jp2Zero
    mov rax,[rbx+TF_T1]
    lea rcx,[rax+T1_RECON]
    mov edx,4096
    call Jp2Zero
    mov qword [rsp+80],0            ; pass idx
    mov qword [rsp+88],0            ; seg idx
.segloop:
    mov rax,[rsp+80]
    cmp rax,[rsp+72]
    jae .segsdone
    mov rax,[rsp+8]
    movzx eax,byte [rax+91]
    cmp [rsp+88],rax
    jae .segsdone
    mov rax,[rsp+8]
    mov ecx,[rax+92]
    add rcx,[rsp+88]
    shl rcx,5
    add rcx,[rbx+TF_SEG]
    mov [rsp+96],rcx                ; seg ptr
    ; raw ?
    mov rax,[rbx+TF_T1]
    mov qword [rax+T1_MQ+80],0
    test qword [rax+T1_CUR+32],1
    jz .mqseg
    cmp qword [rsp+80],10
    jb .mqseg
    mov rax,[rsp+80]
    xor edx,edx
    mov rcx,3
    div rcx
    test rdx,rdx
    jz .mqseg
    mov rax,[rbx+TF_T1]
    mov qword [rax+T1_MQ+80],1
    mov rcx,[rsp+96]
    mov rax,[rcx]
    add rax,[rbx+TF_SEGDATA]
    mov rcx,[rcx+8]
    call Jp2RawInit
    jmp .segpasses
.mqseg:
    mov rcx,[rsp+96]
    mov rax,[rcx]
    add rax,[rbx+TF_SEGDATA]
    mov rcx,[rcx+8]
    call Jp2MqInit
.segpasses:
    mov qword [rsp+104],0           ; sp
.sploop:
    mov rax,[rsp+96]
    mov rax,[rax+16]
    cmp [rsp+104],rax
    jae .spdone
    mov rax,[rsp+80]
    cmp rax,[rsp+72]
    jae .spdone
    ; reset style
    mov rax,[rbx+TF_T1]
    test qword [rax+T1_CUR+32],2
    jz .noreset
    cmp qword [rsp+80],0
    je .noreset
    cmp qword [rax+T1_MQ+80],0
    jne .noreset
    call Jp2MqResetCtx
.noreset:
    ; ptype/bp
    cmp qword [rsp+80],0
    je .firstpass
    mov rax,[rsp+80]
    dec rax
    xor edx,edx
    mov rcx,3
    div rcx
    mov [rsp+112],rdx               ; ptype 0 SPP 1 MRP 2 CUP
    mov rax,[rsp+56]
    sub rax,2
    sub rax,[rsp+80]
    ; bp = numbps-2-(pass-1)/3 ; rax quotient dans rax apres div? refaire
    mov rax,[rsp+80]
    dec rax
    xor edx,edx
    mov rcx,3
    div rcx
    mov rcx,[rsp+56]
    sub rcx,2
    sub rcx,rax
    mov [rsp+120],rcx               ; bp
    jmp .passrun
.firstpass:
    mov qword [rsp+112],2
    mov rax,[rsp+56]
    dec rax
    mov [rsp+120],rax
.passrun:
    mov rax,[rsp+112]
    mov rcx,[rsp+120]
    call Jp2Tier1Pass
    ; segmentation symbol apres CUP
    cmp qword [rsp+112],2
    jne .nosegsym
    mov rax,[rbx+TF_T1]
    test qword [rax+T1_CUR+32],0x20
    jz .nosegsym
    cmp qword [rax+T1_MQ+80],0
    jne .nosegsym
    mov qword [rsp+128],0
.segsymloop:
    cmp qword [rsp+128],4
    jae .nosegsym
    mov eax,18
    call Jp2MqDecode
    inc qword [rsp+128]
    jmp .segsymloop
.nosegsym:
    inc qword [rsp+80]
    inc qword [rsp+104]
    jmp .sploop
.spdone:
    inc qword [rsp+88]
    jmp .segloop
.segsdone:
    mov rax,[rsp+8]
    mov [rbx+TF_TMP+432],rax
    mov rax,[rsp+16]
    mov [rbx+TF_TMP+440],rax
    mov rax,[rsp+32]
    mov [rbx+TF_TMP+448],rax
    mov rax,[rsp+40]
    mov [rbx+TF_TMP+456],rax
    mov rax,[rsp+56]
    mov [rbx+TF_TMP+464],rax
    mov rax,[rsp+72]
    mov [rbx+TF_TMP+472],rax
    call Jp2Tier1Reconstruct
    test eax,eax
    jz .fail
.doneok:
    mov eax,1
    jmp .done
.bad:
    mov edx,6
    xor ecx,ecx
    call Jp2Fail
    jmp .done
.fail:
    xor eax,eax
.done:
    add rsp,512
    pop rbx
    ret

; Jp2Tier1Pass(rax=ptype, rcx=bp) ; cadre appelant champs via TF_TMP
Jp2Tier1Pass:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov [rsp],rax
    mov [rsp+8],rcx
    mov qword [rsp+16],0            ; y0 stripe
.stripeloop:
    mov rax,[rbx+TF_T1]
    mov rax,[rax+T1_CUR+16]
    cmp [rsp+16],rax
    jae .done
    mov qword [rsp+24],0            ; x
.xloop:
    mov rax,[rbx+TF_T1]
    mov rax,[rax+T1_CUR+8]
    cmp [rsp+24],rax
    jae .xdone
    mov rax,[rsp+16]
    mov [rsp+32],rax                ; y
.yloop:
    mov rax,[rsp+16]
    add rax,4
    cmp [rsp+32],rax
    jae .ydone
    mov rax,[rbx+TF_T1]
    mov rax,[rax+T1_CUR+16]
    cmp [rsp+32],rax
    jae .ydone
    mov rax,[rsp+32]
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+24]
    mov [rsp+40],rax                ; i
    cmp qword [rsp],0
    je .spp
    cmp qword [rsp],1
    je .mrp
    jmp .cup
.spp:
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    cmp byte [rax+T1_SIG+rcx],0
    jne .next
    mov rax,[rsp+24]
    mov rcx,[rsp+32]
    call Jp2Neighbors
    mov rax,[rbx+TF_TMP+392]
    add rax,[rbx+TF_TMP+400]
    add rax,[rbx+TF_TMP+408]
    test rax,rax
    jnz .sppcode
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    mov byte [rax+T1_VIS+rcx],0
    jmp .next
.sppcode:
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    mov byte [rax+T1_VIS+rcx],1
    call Jp2SigCtx
    call Jp2DecBit
    test eax,eax
    jz .next
    call Jp2BecomeSig
    jmp .next
.mrp:
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    cmp byte [rax+T1_SIG+rcx],0
    je .next
    mov eax,[rax+T1_MAG+rcx*4]
    mov rcx,[rsp+8]
    inc rcx
    shr rax,cl
    test rax,rax
    jz .next
    mov rax,[rbx+TF_T1]
    cmp qword [rax+T1_MQ+80],0
    jne .mrpraw
    mov rcx,[rsp+40]
    cmp byte [rax+T1_REF+rcx],0
    jne .mrpctx16
    mov rax,[rsp+24]
    mov rcx,[rsp+32]
    call Jp2Neighbors
    mov rax,[rbx+TF_TMP+392]
    add rax,[rbx+TF_TMP+400]
    add rax,[rbx+TF_TMP+408]
    test rax,rax
    jz .mrpctx14
    mov eax,15
    jmp .mrpdecode
.mrpctx14:
    mov eax,14
    jmp .mrpdecode
.mrpctx16:
    mov eax,16
.mrpdecode:
    call Jp2MqDecode
    jmp .mrpbit
.mrpraw:
    call Jp2RawBit
.mrpbit:
    mov rcx,[rbx+TF_T1]
    mov rdx,[rsp+40]
    mov byte [rcx+T1_REF+rdx],1
    mov r8,[rsp+8]
    mov [rcx+T1_RECON+rdx],r8b
    test eax,eax
    jz .next
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    mov edx,1
    mov r8,[rsp+8]
    mov rcx,r8
    shl edx,cl
    mov rcx,[rsp+40]
    or [rax+T1_MAG+rcx*4],edx
    jmp .next
.cup:
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    cmp byte [rax+T1_SIG+rcx],0
    jne .cupclear
    cmp byte [rax+T1_VIS+rcx],1
    je .cupclear
    jmp .cupruncheck
.cupclear:
    mov byte [rax+T1_VIS+rcx],0
    jmp .next
.cupruncheck:
    mov rax,[rsp+32]
    and rax,3
    jnz .cupnormal
    mov rax,[rsp+32]
    add rax,3
    mov rcx,[rbx+TF_T1]
    cmp rax,[rcx+T1_CUR+16]
    jae .cupnormal
    ; verifier run
    mov qword [rsp+48],1            ; run_ok
    mov qword [rsp+56],0            ; k
.runcheck:
    cmp qword [rsp+56],4
    jae .runcheckdone
    mov rax,[rsp+32]
    add rax,[rsp+56]
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+24]
    mov [rsp+64],rax
    mov rcx,[rbx+TF_T1]
    cmp byte [rcx+T1_SIG+rax],0
    jne .runnotok
    cmp byte [rcx+T1_VIS+rax],0
    jne .runnotok
    mov rax,[rsp+24]
    mov rcx,[rsp+32]
    add rcx,[rsp+56]
    call Jp2Neighbors
    mov rax,[rbx+TF_TMP+392]
    add rax,[rbx+TF_TMP+400]
    add rax,[rbx+TF_TMP+408]
    test rax,rax
    jnz .runnotok
    inc qword [rsp+56]
    jmp .runcheck
.runnotok:
    mov qword [rsp+48],0
.runcheckdone:
    cmp qword [rsp+48],0
    je .cupnormal
    mov eax,17
    call Jp2DecBit
    test eax,eax
    jnz .runpos
    ; run0 : marquer suivants visited=2
    mov qword [rsp+56],1
.run0loop:
    cmp qword [rsp+56],4
    jae .next
    mov rax,[rsp+32]
    add rax,[rsp+56]
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+24]
    mov rcx,[rbx+TF_T1]
    mov byte [rcx+T1_VIS+rax],2
    inc qword [rsp+56]
    jmp .run0loop
.runpos:
    mov eax,18
    call Jp2DecBit
    mov [rsp+72],rax
    mov eax,18
    call Jp2DecBit
    mov rcx,[rsp+72]
    shl rcx,1
    or rcx,rax
    mov [rsp+72],rcx                ; pos
    mov qword [rsp+56],0
.runposloop:
    mov rax,[rsp+72]
    cmp [rsp+56],rax
    jae .runpossig
    mov rax,[rsp+32]
    add rax,[rsp+56]
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+24]
    mov rcx,[rbx+TF_T1]
    mov byte [rcx+T1_VIS+rax],2
    inc qword [rsp+56]
    jmp .runposloop
.runpossig:
    mov rax,[rsp+32]
    add rax,[rsp+72]
    mov [rsp+80],rax                ; yy
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+24]
    mov [rsp+40],rax
    ; devenir significatif a (x,yy) : champs temporaires pour BecomeSig
    mov rax,[rsp+32]
    mov [rsp+88],rax
    mov rax,[rsp+80]
    mov [rsp+32],rax
    call Jp2BecomeSig
    mov rax,[rsp+88]
    mov [rsp+32],rax
    jmp .next
.cupnormal:
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+40]
    cmp byte [rax+T1_VIS+rcx],2
    jne .cupcode
    mov byte [rax+T1_VIS+rcx],0
    jmp .next
.cupcode:
    mov rax,[rsp+24]
    mov rcx,[rsp+32]
    call Jp2Neighbors
    call Jp2SigCtx
    call Jp2DecBit
    test eax,eax
    jz .next
    call Jp2BecomeSig
.next:
    inc qword [rsp+32]
    jmp .yloop
.ydone:
    inc qword [rsp+24]
    jmp .xloop
.xdone:
    add qword [rsp+16],4
    jmp .stripeloop
.done:
    add rsp,256
    pop rbx
    ret

; Jp2BecomeSig : cadre Tier1Pass [rsp+24]=x [rsp+32]=y [rsp+40]=i [rsp+8]=bp
; Ici push rbx,sub128 ; appelant rsp = rsp+8+128
Jp2BecomeSig:
    push rbx
    sub rsp,128
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+16+128+40]
    mov byte [rax+T1_SIG+rcx],1
    mov rdx,[rsp+16+128+8]
    mov [rax+T1_RECON+rcx],dl
    mov edx,1
    mov rcx,[rsp+16+128+8]
    shl edx,cl
    mov rcx,[rsp+16+128+40]
    or [rax+T1_MAG+rcx*4],edx
    mov rax,[rsp+16+128+24]
    mov rcx,[rsp+16+128+32]
    call Jp2DecodeSign
    mov rcx,[rbx+TF_T1]
    mov rdx,[rsp+16+128+40]
    mov [rcx+T1_SIGN+rdx],al
    add rsp,128
    pop rbx
    ret

; Jp2Tier1Reconstruct : TF_TMP+432 cblk,+440 param,+448 exp,+456 mant,
; +464 numbps,+472 total passes
Jp2Tier1Reconstruct:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov rax,[rbx+TF_TMP+432]
    mov [rsp],rax
    mov rax,[rbx+TF_TMP+440]
    mov [rsp+8],rax
    ; gain
    mov rax,[rsp]
    mov rax,[rax+48]
    test rax,rax
    jz .gain0
    cmp rax,3
    je .gain2
    mov qword [rsp+16],1
    jmp .gaindone
.gain0:
    mov qword [rsp+16],0
    jmp .gaindone
.gain2:
    mov qword [rsp+16],2
.gaindone:
    mov rax,[rsp]
    mov rcx,[rax+32]
    shl rcx,6
    add rcx,[r12+JP2_ST_COMP]
    mov rax,[rcx]                   ; depth
    add rax,[rsp+16]
    sub rax,[rbx+TF_TMP+448]        ; Rb-exp
    mov [rsp+24],rax
    ; delta float dans xmm6
    mov rax,[rbx+TF_TMP+456]
    cvtsi2ss xmm6,rax
    mov eax,0x3A000000              ; 1/2048
    movd xmm7,eax
    mulss xmm6,xmm7
    movss xmm7,[rel Jp2F32_1]
    addss xmm6,xmm7
    mov rax,[rsp+24]
    add rax,127
    shl rax,23
    movd xmm7,eax
    mulss xmm6,xmm7                 ; delta
    ; lowest
    cmp qword [rbx+TF_TMP+472],1
    je .lowest1
    mov rax,[rbx+TF_TMP+472]
    sub rax,2
    xor edx,edx
    mov rcx,3
    div rcx
    mov rcx,[rbx+TF_TMP+464]
    sub rcx,2
    sub rcx,rax
    mov [rsp+32],rcx
    jmp .offset
.lowest1:
    mov rax,[rbx+TF_TMP+464]
    dec rax
    mov [rsp+32],rax
.offset:
    xorps xmm5,xmm5                 ; offset
    mov rax,[rsp+8]
    cmp qword [rax+JP2_CP_TRANS],0
    je .offset97
    cmp qword [rsp+32],0
    jle .offsetdone
    mov rcx,[rsp+32]
    dec rcx
    mov eax,1
    shl rax,cl
    cvtsi2ss xmm5,rax
    jmp .offsetdone
.offset97:
    mov rax,[rsp+32]
    test rax,rax
    jns .off97pos
    xor eax,eax
.off97pos:
    ; offset = 0.5 * 2^rax
    add rax,126
    shl rax,23
    movd xmm5,eax
.offsetdone:
    ; bandtab ptr
    mov rax,[rsp]
    mov rcx,[rax+32]
    imul rcx,rcx,33
    add rcx,[rax+40]
    shl rcx,2
    add rcx,[rax+48]
    shl rcx,6
    add rcx,[rbx+TF_BANDTAB]
    mov [rsp+40],rcx
    mov qword [rsp+48],0            ; yy
.yloop:
    mov rax,[rsp]
    mov rax,[rax+24]
    cmp [rsp+48],rax
    jae .ydone
    mov qword [rsp+56],0            ; xx
.xloop:
    mov rax,[rsp]
    mov rax,[rax+16]
    cmp [rsp+56],rax
    jae .xdone
    mov rax,[rsp+48]
    mov rcx,[rbx+TF_T1]
    imul rax,[rcx+T1_CUR+8]
    add rax,[rsp+56]
    mov [rsp+64],rax                ; i
    mov rcx,[rbx+TF_T1]
    mov eax,[rcx+T1_MAG+rax*4]
    test eax,eax
    jz .next
    mov rcx,[rbx+TF_T1]
    mov rdx,[rsp+64]
    movzx ecx,byte [rcx+T1_RECON+rdx]
    test rcx,rcx
    jnz .recoffpos
    mov rcx,[rsp+8]
    cmp qword [rcx+JP2_CP_TRANS],0
    jne .recoffzero
    movss xmm5,[rel Jp2F32Half]
    jmp .recoffdone
.recoffzero:
    xorps xmm5,xmm5
    jmp .recoffdone
.recoffpos:
    dec rcx
    add rcx,127
    shl rcx,23
    movd xmm5,ecx
.recoffdone:
    cvtsi2ss xmm0,rax
    addss xmm0,xmm5
    mulss xmm0,xmm6
    mov rax,[rbx+TF_T1]
    mov rcx,[rsp+64]
    cmp byte [rax+T1_SIGN+rcx],0
    je .signok
    xorps xmm0,[rel Jp2F32SignMask]
.signok:
    ; destination bandtab
    mov rax,[rsp]
    mov rax,[rax+8]
    add rax,[rsp+48]
    mov rcx,[rsp+40]
    sub rax,[rcx+16]
    imul rax,[rcx+24]
    mov rcx,[rsp]
    mov rcx,[rcx]
    add rcx,[rsp+56]
    mov rdx,[rsp+40]
    sub rcx,[rdx+8]
    add rax,rcx
    mov rcx,[rsp+40]
    mov rcx,[rcx]
    movss [rcx+rax*4],xmm0
.next:
    inc qword [rsp+56]
    jmp .xloop
.xdone:
    inc qword [rsp+48]
    jmp .yloop
.ydone:
    mov eax,1
    add rsp,256
    pop rbx
    ret

; ---------------------------------------------------------------- DWT
; Jp2Reflect(rax=i, rcx=n) -> rax
Jp2Reflect:
    cmp rcx,1
    jle .zero
.loop:
    test rax,rax
    jns .pos
    neg rax
    jmp .loop
.pos:
    cmp rax,rcx
    jb .done
    mov rdx,rcx
    lea rdx,[rdx*2-2]
    sub rdx,rax
    mov rax,rdx
    jmp .loop
.zero:
    xor eax,eax
.done:
    ret

; Jp2IdwtLine : TF_TMP+480 ptr, +488 n, +496 cas, +504 trans, +512 tmp
; tmp = copie ligne (float), resultat dans ptr
Jp2IdwtLine:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    cmp qword [rbx+TF_TMP+488],1
    jl .done
    je .single
    ; copie ptr -> tmp
    mov rcx,[rbx+TF_TMP+512]
    mov rdx,[rbx+TF_TMP+480]
    mov r8,[rbx+TF_TMP+488]
    shl r8,2
    call Jp2Copy
    cmp qword [rbx+TF_TMP+504],1
    je .t53
    jmp .t97
    jmp .t53check
.single:
    cmp qword [rbx+TF_TMP+496],1
    jne .done
    mov rcx,[rbx+TF_TMP+480]
    movss xmm0,[rcx]
    movss xmm1,[rel Jp2F32Half]
    mulss xmm0,xmm1
    roundss xmm0,xmm0,3
    movss [rcx],xmm0
    jmp .done
.t53check:
.t53:
    ; low
    mov qword [rsp],0
.lowloop:
    mov rax,[rbx+TF_TMP+488]
    cmp [rsp],rax
    jae .lowdone
    mov rax,[rsp]
    and rax,1
    cmp rax,[rbx+TF_TMP+496]
    jne .lownext
    mov rax,[rsp]
    dec rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+512]
    movss xmm0,[rcx+rax*4]
    mov rax,[rsp]
    inc rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+512]
    addss xmm0,[rcx+rax*4]
    mov eax,0x40000000
    movd xmm1,eax
    addss xmm0,xmm1
    mov eax,0x3E800000
    movd xmm1,eax
    mulss xmm0,xmm1
    ; floor
    roundss xmm0,xmm0,1
    mov rcx,[rbx+TF_TMP+512]
    mov rax,[rsp]
    movss xmm1,[rcx+rax*4]
    subss xmm1,xmm0
    mov rcx,[rbx+TF_TMP+480]
    movss [rcx+rax*4],xmm1
.lownext:
    inc qword [rsp]
    jmp .lowloop
.lowdone:
    mov qword [rsp],0
.highloop:
    mov rax,[rbx+TF_TMP+488]
    cmp [rsp],rax
    jae .done
    mov rax,[rsp]
    and rax,1
    cmp rax,[rbx+TF_TMP+496]
    je .highnext
    mov rax,[rsp]
    dec rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+480]
    movss xmm0,[rcx+rax*4]
    mov rax,[rsp]
    inc rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+480]
    addss xmm0,[rcx+rax*4]
    movss xmm1,[rel Jp2F32Half]
    mulss xmm0,xmm1
    roundss xmm0,xmm0,1
    mov rcx,[rbx+TF_TMP+512]
    mov rax,[rsp]
    movss xmm1,[rcx+rax*4]
    addss xmm1,xmm0
    mov rcx,[rbx+TF_TMP+480]
    movss [rcx+rax*4],xmm1
.highnext:
    inc qword [rsp]
    jmp .highloop
.t97:
    ; scale low *K, high /K dans tmp, resultat tmp puis copie ptr
    mov qword [rsp],0
.scaleloop:
    mov rax,[rbx+TF_TMP+488]
    cmp [rsp],rax
    jae .scaledone
    mov rcx,[rbx+TF_TMP+512]
    mov rax,[rsp]
    movss xmm0,[rcx+rax*4]
    mov rax,[rsp]
    and rax,1
    cmp rax,[rbx+TF_TMP+496]
    je .scalelow
    movss xmm1,[rel Jp2F32InvK]
    mulss xmm0,xmm1
    jmp .scalestore
.scalelow:
    movss xmm1,[rel Jp2F32K]
    mulss xmm0,xmm1
.scalestore:
    mov rcx,[rbx+TF_TMP+512]
    mov rax,[rsp]
    movss [rcx+rax*4],xmm0
    inc qword [rsp]
    jmp .scaleloop
.scaledone:
    ; etapes : delta low, gamma high, beta low, alpha high
    mov qword [rsp+8],0             ; etape
.steploop:
    cmp qword [rsp+8],4
    jae .stepdone
    mov qword [rsp],0
.stepline:
    mov rax,[rbx+TF_TMP+488]
    cmp [rsp],rax
    jae .steplinedone
    mov rax,[rsp]
    and rax,1
    mov rcx,[rsp+8]
    and rcx,1
    ; etape paire -> low (parite=cas), impaire -> high
    test rcx,rcx
    jnz .stephigh
    cmp rax,[rbx+TF_TMP+496]
    jne .stepnext
    jmp .stepapply
.stephigh:
    cmp rax,[rbx+TF_TMP+496]
    je .stepnext
.stepapply:
    mov rax,[rsp]
    dec rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+512]
    movss xmm0,[rcx+rax*4]
    mov rax,[rsp]
    inc rax
    mov rcx,[rbx+TF_TMP+488]
    call Jp2Reflect
    mov rcx,[rbx+TF_TMP+512]
    addss xmm0,[rcx+rax*4]
    cmp qword [rsp+8],0
    je .coefdelta
    cmp qword [rsp+8],1
    je .coefgamma
    cmp qword [rsp+8],2
    je .coefbeta
    movss xmm1,[rel Jp2F32Alpha]
    jmp .coefdone
.coefdelta:
    movss xmm1,[rel Jp2F32Delta]
    jmp .coefdone
.coefgamma:
    movss xmm1,[rel Jp2F32Gamma]
    jmp .coefdone
.coefbeta:
    movss xmm1,[rel Jp2F32Beta]
.coefdone:
    mulss xmm0,xmm1
    mov rcx,[rbx+TF_TMP+512]
    mov rax,[rsp]
    movss xmm1,[rcx+rax*4]
    subss xmm1,xmm0
    movss [rcx+rax*4],xmm1
.stepnext:
    inc qword [rsp]
    jmp .stepline
.steplinedone:
    inc qword [rsp+8]
    jmp .steploop
.stepdone:
    mov rcx,[rbx+TF_TMP+480]
    mov rdx,[rbx+TF_TMP+512]
    mov r8,[rbx+TF_TMP+488]
    shl r8,2
    call Jp2Copy
.done:
    add rsp,256
    pop rbx
    ret

; Jp2DwtMctCopy
Jp2DwtMctCopy:
    push rbx
    sub rsp,512
    mov rbx,[r12+JP2_ST_TILECUR]
    mov edx,7
    call Jp2SetStage
    ; buffers apres bandes : TF_TMP+216
    mov rax,[rbx+TF_TMP+216]
    mov [rsp],rax                   ; ping
    sub rax,[rbx+TF_COEFF]
    mov [rsp+160],rax               ; bandbytes (borne aire cible)
    mov rax,[rsp+160]
    shl rax,2
    add rax,[rsp]
    mov [rsp+168],rax               ; curseur plans tuile
    mov qword [rsp+8],0             ; comp
.comploop:
    mov rax,[rsp+8]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .compdone
    shl rax,9
    add rax,[rbx+TF_PARAMS]
    mov [rsp+16],rax                ; param
    mov rax,[rsp+8]
    imul rax,rax,33
    shl rax,6
    add rax,[rbx+TF_COMPR]
    mov rax,[rax+48]
    mov [rsp+24],rax                ; target
    ; cur = bandtab comp,r0,band0
    mov rax,[rsp+8]
    imul rax,rax,33
    shl rax,2
    shl rax,6
    add rax,[rbx+TF_BANDTAB]
    mov [rsp+32],rax
    mov rcx,[rax]
    mov [rsp+40],rcx                ; cur ptr
    mov rcx,[rax+8]
    mov [rsp+48],rcx                ; curx0
    mov rcx,[rax+16]
    mov [rsp+56],rcx                ; cury0
    mov rcx,[rax+24]
    mov [rsp+64],rcx                ; curw
    mov rcx,[rax+32]
    mov [rsp+72],rcx                ; curh
    mov qword [rsp+80],1            ; r
.resloop:
    mov rax,[rsp+24]
    cmp [rsp+80],rax
    ja .resdone
    ; coords resolution
    mov rax,[rsp+16]
    mov [r12+JP2_ST_TMP+488],rax
    mov rax,[rbx+TF_TILE]
    mov rcx,[rsp+8]
    call Jp2CompTileCoords
    mov rax,[rsp+80]
    mov [r12+JP2_ST_TMP+360],rax
    call Jp2ResCoords
    mov rax,[r12+JP2_ST_TMP+376]
    mov [rsp+88],rax                ; trx0
    mov rax,[r12+JP2_ST_TMP+384]
    mov [rsp+96],rax                ; try0
    mov rax,[r12+JP2_ST_TMP+392]
    sub rax,[rsp+88]
    jns .nwok
    xor eax,eax
.nwok:
    mov [rsp+104],rax               ; nw
    mov rax,[r12+JP2_ST_TMP+400]
    sub rax,[rsp+96]
    jns .nhok
    xor eax,eax
.nhok:
    mov [rsp+112],rax               ; nh
    ; nxt buffer : ping si r impair, pong sinon ; taille max estimee
    ; par aire bandes : utiliser deux zones de 8 Mio? Non : calculer
    ; depuis coeff restant, verifier borne scratch.
    mov rax,[rsp]
    mov [rsp+120],rax               ; nxt = ping
    test qword [rsp+80],1
    jnz .nxtok
    mov rax,[rsp+160]
    add rax,[rsp]
    mov [rsp+120],rax
.nxtok:
    ; zero nxt
    mov rcx,[rsp+120]
    mov rdx,[rsp+104]
    imul rdx,[rsp+112]
    shl rdx,2
    call Jp2Zero
    ; placer LL
    mov rax,[rsp+40]
    mov [rbx+TF_TMP+520],rax
    mov rax,[rsp+48]
    mov [rbx+TF_TMP+528],rax
    mov rax,[rsp+56]
    mov [rbx+TF_TMP+536],rax
    mov rax,[rsp+64]
    mov [rbx+TF_TMP+544],rax
    mov rax,[rsp+72]
    mov [rbx+TF_TMP+552],rax
    mov qword [rbx+TF_TMP+560],0
    mov qword [rbx+TF_TMP+568],0
    mov rax,[rsp+120]
    mov [rbx+TF_TMP+576],rax
    mov rax,[rsp+88]
    mov [rbx+TF_TMP+584],rax
    mov rax,[rsp+96]
    mov [rbx+TF_TMP+592],rax
    mov rax,[rsp+104]
    mov [rbx+TF_TMP+600],rax
    mov rax,[rsp+112]
    mov [rbx+TF_TMP+608],rax
    call Jp2PlaceBand
    ; bandes 1,2,3
    mov qword [rsp+128],1
.bandloop:
    cmp qword [rsp+128],3
    ja .banddone
    mov rax,[rsp+8]
    imul rax,rax,33
    add rax,[rsp+80]
    shl rax,2
    add rax,[rsp+128]
    shl rax,6
    add rax,[rbx+TF_BANDTAB]
    mov [rsp+136],rax
    mov rcx,[rax]
    mov [rbx+TF_TMP+520],rcx
    mov rcx,[rax+8]
    mov [rbx+TF_TMP+528],rcx
    mov rcx,[rax+16]
    mov [rbx+TF_TMP+536],rcx
    mov rcx,[rax+24]
    mov [rbx+TF_TMP+544],rcx
    mov rcx,[rax+32]
    mov [rbx+TF_TMP+552],rcx
    mov rax,[rsp+128]
    and rax,1
    mov [rbx+TF_TMP+560],rax
    mov rax,[rsp+128]
    shr rax,1
    and rax,1
    mov [rbx+TF_TMP+568],rax
    call Jp2PlaceBand
    inc qword [rsp+128]
    jmp .bandloop
.banddone:
    ; idwt2d lignes puis colonnes
    mov rax,[rsp+120]
    mov [rbx+TF_TMP+616],rax
    mov rax,[rsp+104]
    mov [rbx+TF_TMP+624],rax
    mov rax,[rsp+112]
    mov [rbx+TF_TMP+632],rax
    mov rax,[rsp+88]
    mov [rbx+TF_TMP+640],rax
    mov rax,[rsp+96]
    mov [rbx+TF_TMP+648],rax
    mov rax,[rsp+16]
    mov rax,[rax+JP2_CP_TRANS]
    mov [rbx+TF_TMP+656],rax
    mov rax,[rsp+160]
    lea rax,[rax*2]
    add rax,[rsp]
    mov [rbx+TF_TMP+664],rax        ; tmp ligne
    mov rax,[rsp+160]
    lea rax,[rax+rax*2]
    add rax,[rsp]
    mov [rbx+TF_TMP+672],rax        ; tmp colonne
    call Jp2Idwt2d
    mov rax,[rsp+120]
    mov [rsp+40],rax
    mov rax,[rsp+88]
    mov [rsp+48],rax
    mov rax,[rsp+96]
    mov [rsp+56],rax
    mov rax,[rsp+104]
    mov [rsp+64],rax
    mov rax,[rsp+112]
    mov [rsp+72],rax
    inc qword [rsp+80]
    jmp .resloop
.resdone:
    ; copier cur vers plan tuile dedie (apres tmp ligne)
    mov rax,[rsp+64]
    imul rax,[rsp+72]
    shl rax,2
    mov [rsp+144],rax               ; octets plan
    mov rax,[rsp+168]
    mov [rsp+152],rax               ; tile plane ptr
    mov rcx,[rsp+144]
    add rcx,63
    and rcx,-64
    add [rsp+168],rcx
    ; verifier borne scratch
    mov rcx,rax
    add rcx,[rsp+144]
    mov rdx,[r12+JP2_ST_SCRATCH]
    add rdx,[r12+JP2_ST_SCRATCHCAP]
    cmp rcx,rdx
    ja .toosmall
    mov rcx,[rsp+152]
    mov rdx,[rsp+40]
    mov r8,[rsp+144]
    call Jp2Copy
    mov rax,[rsp+8]
    mov rcx,[rsp+152]
    mov [rbx+TF_PLANES+rax*8],rcx
    lea rcx,[rbx+TF_PLANEDIM]
    mov rax,[rsp+8]
    shl rax,5
    add rcx,rax
    mov rax,[rsp+48]
    mov [rcx],rax
    mov rax,[rsp+56]
    mov [rcx+8],rax
    mov rax,[rsp+64]
    mov [rcx+16],rax
    mov rax,[rsp+72]
    mov [rcx+24],rax
    inc qword [rsp+8]
    jmp .comploop
.compdone:
    call Jp2MctTile
    call Jp2CopyTilePlanes
    mov eax,1
    jmp .done
.toosmall:
    mov rax,[r12+JP2_ST_WORKNEED]
    add rax,67108864
    mov [r12+JP2_ST_WORKNEED],rax
    mov qword [r12+JP2_ST_RET],3
    xor eax,eax
.done:
    add rsp,512
    pop rbx
    ret

; Jp2PlaceBand : TF_TMP+520 src,+528 sx0,+536 sy0,+544 sw,+552 sh,
; +560 parx,+568 pary,+576 dst,+584 dx0,+592 dy0,+600 dw,+608 dh
Jp2PlaceBand:
    push rbx
    sub rsp,128
    mov rbx,[r12+JP2_ST_TILECUR]
    mov qword [rsp],0               ; yy
.yloop:
    mov rax,[rbx+TF_TMP+552]
    cmp [rsp],rax
    jae .done
    mov rax,[rbx+TF_TMP+536]
    add rax,[rsp]
    lea rax,[rax*2]
    add rax,[rbx+TF_TMP+568]
    sub rax,[rbx+TF_TMP+592]
    mov [rsp+8],rax                ; dy
    cmp rax,0
    jl .ynext
    cmp rax,[rbx+TF_TMP+608]
    jae .ynext
    mov qword [rsp+16],0            ; xx
.xloop:
    mov rax,[rbx+TF_TMP+544]
    cmp [rsp+16],rax
    jae .xdone
    mov rax,[rbx+TF_TMP+528]
    add rax,[rsp+16]
    lea rax,[rax*2]
    add rax,[rbx+TF_TMP+560]
    sub rax,[rbx+TF_TMP+584]
    mov [rsp+24],rax               ; dx
    cmp rax,0
    jl .xnext
    cmp rax,[rbx+TF_TMP+600]
    jae .xnext
    mov rax,[rsp]
    imul rax,[rbx+TF_TMP+544]
    add rax,[rsp+16]
    mov rcx,[rbx+TF_TMP+520]
    mov eax,[rcx+rax*4]
    mov rcx,[rsp+8]
    imul rcx,[rbx+TF_TMP+600]
    add rcx,[rsp+24]
    mov rdx,[rbx+TF_TMP+576]
    mov [rdx+rcx*4],eax
.xnext:
    inc qword [rsp+16]
    jmp .xloop
.xdone:
.ynext:
    inc qword [rsp]
    jmp .yloop
.done:
    add rsp,128
    pop rbx
    ret

; Jp2Idwt2d : TF_TMP+616 ptr,+624 w,+632 h,+640 x0,+648 y0,+656 trans,+664 tmp
Jp2Idwt2d:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov qword [rsp],0               ; yy
.rowloop:
    mov rax,[rbx+TF_TMP+632]
    cmp [rsp],rax
    jae .rowdone
    mov rax,[rsp]
    imul rax,[rbx+TF_TMP+624]
    shl rax,2
    add rax,[rbx+TF_TMP+616]
    mov [rbx+TF_TMP+480],rax
    mov rax,[rbx+TF_TMP+624]
    mov [rbx+TF_TMP+488],rax
    mov rax,[rbx+TF_TMP+640]
    and rax,1
    mov [rbx+TF_TMP+496],rax
    mov rax,[rbx+TF_TMP+656]
    mov [rbx+TF_TMP+504],rax
    mov rax,[rbx+TF_TMP+664]
    mov [rbx+TF_TMP+512],rax
    call Jp2IdwtLine
    inc qword [rsp]
    jmp .rowloop
.rowdone:
    mov qword [rsp],0               ; xx
.colloop:
    mov rax,[rbx+TF_TMP+624]
    cmp [rsp],rax
    jae .done
    ; extraire colonne vers tmp2 = tmp+1Mio, transformer, remettre
    mov qword [rsp+8],0
.extract:
    mov rax,[rbx+TF_TMP+632]
    cmp [rsp+8],rax
    jae .extractdone
    mov rax,[rsp+8]
    imul rax,[rbx+TF_TMP+624]
    add rax,[rsp]
    mov rcx,[rbx+TF_TMP+616]
    mov eax,[rcx+rax*4]
    mov rcx,[rbx+TF_TMP+664]
    mov rcx,[rbx+TF_TMP+672]
    mov rdx,[rsp+8]
    mov [rcx+rdx*4],eax
    inc qword [rsp+8]
    jmp .extract
.extractdone:
    mov rax,[rbx+TF_TMP+672]
    mov [rbx+TF_TMP+480],rax
    mov rax,[rbx+TF_TMP+632]
    mov [rbx+TF_TMP+488],rax
    mov rax,[rbx+TF_TMP+648]
    and rax,1
    mov [rbx+TF_TMP+496],rax
    mov rax,[rbx+TF_TMP+656]
    mov [rbx+TF_TMP+504],rax
    mov rax,[rbx+TF_TMP+664]
    mov [rbx+TF_TMP+512],rax
    call Jp2IdwtLine
    mov qword [rsp+8],0
.putback:
    mov rax,[rbx+TF_TMP+632]
    cmp [rsp+8],rax
    jae .putdone
    mov rcx,[rbx+TF_TMP+664]
    mov rcx,[rbx+TF_TMP+672]
    mov rdx,[rsp+8]
    mov eax,[rcx+rdx*4]
    mov rcx,[rsp+8]
    imul rcx,[rbx+TF_TMP+624]
    add rcx,[rsp]
    mov rdx,[rbx+TF_TMP+616]
    mov [rdx+rcx*4],eax
    inc qword [rsp+8]
    jmp .putback
.putdone:
    inc qword [rsp]
    jmp .colloop
.done:
    add rsp,256
    pop rbx
    ret

; Jp2MctTile
Jp2MctTile:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    cmp qword [rbx+TF_MCT],0
    je .done
    cmp qword [r12+JP2_ST_CSIZ],3
    jb .done
    ; dims egales ?
    lea rax,[rbx+TF_PLANEDIM]
    mov rcx,[rax+16]
    cmp rcx,[rax+32+16]
    jne .done
    cmp rcx,[rax+64+16]
    jne .done
    mov rcx,[rax+24]
    cmp rcx,[rax+32+24]
    jne .done
    cmp rcx,[rax+64+24]
    jne .done
    mov rax,[rbx+TF_PLANEDIM+16]
    imul rax,[rbx+TF_PLANEDIM+24]
    mov [rsp],rax                   ; n
    mov rax,[rbx+TF_PARAMS]
    mov rax,[rax+JP2_CP_TRANS]
    mov [rsp+8],rax
    mov qword [rsp+16],0
.loop:
    mov rax,[rsp]
    cmp [rsp+16],rax
    jae .done
    mov rax,[rbx+TF_PLANES]
    mov rcx,[rsp+16]
    movss xmm0,[rax+rcx*4]          ; Y
    mov rax,[rbx+TF_PLANES+8]
    movss xmm1,[rax+rcx*4]          ; U
    mov rax,[rbx+TF_PLANES+16]
    movss xmm2,[rax+rcx*4]          ; V
    cmp qword [rsp+8],1
    je .rct
    ; ICT
    movss xmm3,xmm2
    mov eax,0x3FB387A0
    movd xmm4,eax
    mulss xmm3,xmm4
    addss xmm3,xmm0                 ; R
    movss xmm4,xmm1
    mov eax,0xBEB04B40
    movd xmm5,eax
    mulss xmm4,xmm5
    movss xmm5,xmm2
    mov eax,0xBF36C000
    movd xmm6,eax
    mulss xmm5,xmm6
    addss xmm4,xmm0
    addss xmm4,xmm5                 ; G approx coefficients below fixed
    movss xmm5,xmm1
    mov eax,0x3FE2E000
    movd xmm6,eax
    mulss xmm5,xmm6
    addss xmm5,xmm0                 ; B
    jmp .store
.rct:
    movss xmm3,xmm1
    addss xmm3,xmm2
    movss xmm4,[rel Jp2F32Quarter]
    mulss xmm3,xmm4
    roundss xmm3,xmm3,1
    movss xmm4,xmm0
    subss xmm4,xmm3                 ; G
    movss xmm3,xmm2
    addss xmm3,xmm4                 ; R
    movss xmm5,xmm1
    addss xmm5,xmm4                 ; B
    movss xmm4,xmm4
    ; xmm3=R xmm4=G xmm5=B ; G dans xmm4 deja
    jmp .store
.store:
    mov rax,[rbx+TF_PLANES]
    mov rcx,[rsp+16]
    movss [rax+rcx*4],xmm3
    mov rax,[rbx+TF_PLANES+8]
    movss [rax+rcx*4],xmm4
    mov rax,[rbx+TF_PLANES+16]
    movss [rax+rcx*4],xmm5
    inc qword [rsp+16]
    jmp .loop
.done:
    add rsp,256
    pop rbx
    ret

; Jp2CopyTilePlanes
Jp2CopyTilePlanes:
    push rbx
    sub rsp,256
    mov rbx,[r12+JP2_ST_TILECUR]
    mov qword [rsp],0               ; comp
.comploop:
    mov rax,[rsp]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .done
    lea rax,[rbx+TF_PLANEDIM]
    mov rcx,[rsp]
    shl rcx,5
    add rax,rcx
    mov [rsp+8],rax                 ; dim ptr
    mov rax,[rsp]
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov [rsp+16],rax                ; comp info
    mov qword [rsp+24],0            ; yy
.yloop:
    mov rax,[rsp+8]
    mov rax,[rax+24]
    cmp [rsp+24],rax
    jae .ydone
    mov rax,[rsp+8]
    mov rax,[rax+8]
    add rax,[rsp+24]
    mov rcx,[rsp+16]
    sub rax,[rcx+56]
    mov [rsp+32],rax                ; dy
    cmp rax,0
    jl .ynext
    cmp rax,[rcx+40]
    jae .ynext
    mov qword [rsp+40],0            ; xx
.xloop:
    mov rax,[rsp+8]
    mov rax,[rax+16]
    cmp [rsp+40],rax
    jae .xdone
    mov rax,[rsp+8]
    mov rax,[rax]
    add rax,[rsp+40]
    mov rcx,[rsp+16]
    sub rax,[rcx+48]
    mov [rsp+48],rax                ; dx
    cmp rax,0
    jl .xnext
    cmp rax,[rcx+32]
    jae .xnext
    mov rax,[rsp+24]
    mov rcx,[rsp+8]
    imul rax,[rcx+16]
    add rax,[rsp+40]
    mov rcx,[rsp]
    mov rcx,[rbx+TF_PLANES+rcx*8]
    mov eax,[rcx+rax*4]
    mov rcx,[rsp+32]
    mov rdx,[rsp+16]
    imul rcx,[rdx+32]
    add rcx,[rsp+48]
    mov rdx,[rsp]
    mov rdx,[r12+JP2_ST_PLANES+rdx*8]
    mov [rdx+rcx*4],eax
.xnext:
    inc qword [rsp+40]
    jmp .xloop
.xdone:
.ynext:
    inc qword [rsp+24]
    jmp .yloop
.ydone:
    inc qword [rsp]
    jmp .comploop
.done:
    add rsp,256
    pop rbx
    ret

; ---------------------------------------------------------------- sortie
; Jp2ConvertOutput
Jp2ConvertOutput:
    push rbx
    sub rsp,512
    mov edx,8
    call Jp2SetStage
    mov qword [rsp],0               ; oy
.yloop:
    mov rax,[r12+JP2_ST_OUTH]
    cmp [rsp],rax
    jae .done
    mov qword [rsp+8],0             ; ox
.xloop:
    mov rax,[r12+JP2_ST_OUTW]
    cmp [rsp+8],rax
    jae .xdone
    ; vals[4] float a rsp+64
    mov qword [rsp+16],0            ; comp
.valloop:
    mov rax,[rsp+16]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .valdone
    shl rax,6
    add rax,[r12+JP2_ST_COMP]
    mov [rsp+24],rax
    mov rax,[rsp+8]
    mov rcx,[r12+JP2_ST_EXTRA]
    shl rax,cl
    xor edx,edx
    mov rcx,[rsp+24]
    div qword [rcx+16]
    mov [rsp+32],rax                ; cx
    mov rcx,[rsp+24]
    mov rax,[rcx+32]
    test rax,rax
    jz .cxzero
    dec rax
    cmp [rsp+32],rax
    jbe .cxok
    mov [rsp+32],rax
    jmp .cxok
.cxzero:
    mov qword [rsp+32],0
.cxok:
    mov rax,[rsp]
    mov rcx,[r12+JP2_ST_EXTRA]
    shl rax,cl
    xor edx,edx
    mov rcx,[rsp+24]
    div qword [rcx+24]
    mov [rsp+40],rax                ; cy
    mov rcx,[rsp+24]
    mov rax,[rcx+40]
    test rax,rax
    jz .cyzero
    dec rax
    cmp [rsp+40],rax
    jbe .cyok
    mov [rsp+40],rax
    jmp .cyok
.cyzero:
    mov qword [rsp+40],0
.cyok:
    xorps xmm0,xmm0
    mov rax,[rsp+24]
    cmp qword [rax+32],0
    je .valscale
    cmp qword [rax+40],0
    je .valscale
    mov rax,[rsp+40]
    mov rcx,[rsp+24]
    imul rax,[rcx+32]
    add rax,[rsp+32]
    mov rcx,[rsp+16]
    mov rcx,[r12+JP2_ST_PLANES+rcx*8]
    movss xmm0,[rcx+rax*4]
.valscale:
    mov rax,[rsp+24]
    cmp qword [rax+8],0
    jne .signed
    mov rcx,[rax]
    dec rcx
    mov eax,1
    shl rax,cl
    cvtsi2ss xmm1,rax
    addss xmm0,xmm1
.signed:
    mov rax,[rsp+24]
    mov rax,[rax]
    cmp rax,8
    je .valstore
    ja .depthbig
    ; dep<8 : v *= 255/((1<<dep)-1)
    mov rcx,rax
    mov eax,1
    shl rax,cl
    dec rax
    cvtsi2ss xmm1,rax
    movss xmm2,[rel Jp2F32_255]
    divss xmm2,xmm1
    mulss xmm0,xmm2
    jmp .valstore
.depthbig:
    sub rax,8
    mov rcx,rax
    mov eax,1
    shl rax,cl
    cvtsi2ss xmm1,rax
    divss xmm0,xmm1
.valstore:
    mov rax,[rsp+16]
    movss [rsp+64+rax*4],xmm0
    inc qword [rsp+16]
    jmp .valloop
.valdone:
    ; canaux selon cdef : octets ordre + alpha
    movzx eax,byte [r12+JP2_ST_CDEF]
    mov [rsp+80],rax
    movzx eax,byte [r12+JP2_ST_CDEF+1]
    mov [rsp+88],rax
    movzx eax,byte [r12+JP2_ST_CDEF+2]
    mov [rsp+96],rax
    movzx eax,byte [r12+JP2_ST_CDEF+4]
    mov [rsp+104],rax
    cmp qword [rsp+88],255
    jne .ord1ok
    mov rax,[rsp+80]
    mov [rsp+88],rax
.ord1ok:
    cmp qword [rsp+96],255
    jne .ord2ok
    mov rax,[rsp+80]
    mov [rsp+96],rax
.ord2ok:
    ; sans cdef explicite : ajuster selon csiz si cdef defaut
    ; (ParseCdef pose ordre ; defaut 0,1,2,3 alpha255)
    cmp qword [rsp+104],255
    jne .channels
    cmp qword [r12+JP2_ST_CSIZ],2
    je .la
    cmp qword [r12+JP2_ST_CSIZ],4
    je .rgba
    cmp qword [r12+JP2_ST_CSIZ],1
    je .gray
    jmp .channels
.la:
    mov qword [rsp+88],0
    mov qword [rsp+96],0
    mov qword [rsp+104],1
    jmp .channels
.rgba:
    mov qword [rsp+104],3
    jmp .channels
.gray:
    mov qword [rsp+88],0
    mov qword [rsp+96],0
.channels:
    ; sYCC colr 18 et 3 canaux sans MCT : conversion ICT sur vals ordre
    cmp qword [r12+JP2_ST_COLR],18
    jne .nosycc
    cmp qword [r12+JP2_ST_CSIZ],3
    jb .nosycc
    ; Y=vals[o0]-128? sYCC: Y, Cb, Cr centres 128 apres echelle
    mov rax,[rsp+80]
    movss xmm0,[rsp+64+rax*4]
    mov rax,[rsp+88]
    movss xmm1,[rsp+64+rax*4]
    mov eax,0x43000000
    movd xmm3,eax
    subss xmm1,xmm3
    mov rax,[rsp+96]
    movss xmm2,[rsp+64+rax*4]
    subss xmm2,xmm3
    movss xmm3,xmm2
    mov eax,0x3FB387A0
    movd xmm4,eax
    mulss xmm3,xmm4
    addss xmm3,xmm0
    mov rax,[rsp+80]
    movss [rsp+64+rax*4],xmm3
    movss xmm3,xmm1
    mov eax,0xBEB04B40
    movd xmm4,eax
    mulss xmm3,xmm4
    movss xmm4,xmm2
    mov eax,0xBF36C000
    movd xmm5,eax
    mulss xmm4,xmm5
    addss xmm3,xmm0
    addss xmm3,xmm4
    mov rax,[rsp+88]
    movss [rsp+64+rax*4],xmm3
    movss xmm3,xmm1
    mov eax,0x3FE2E000
    movd xmm4,eax
    mulss xmm3,xmm4
    addss xmm3,xmm0
    mov rax,[rsp+96]
    movss [rsp+64+rax*4],xmm3
.nosycc:
    mov rax,[rsp]
    imul rax,[r12+JP2_ST_OUTW]
    add rax,[rsp+8]
    shl rax,2
    add rax,[r14+INF_OUTPTR]
    mov [rsp+112],rax
    mov rax,[rsp+96]
    movss xmm0,[rsp+64+rax*4]
    call Jp2Clamp8
    mov rcx,[rsp+112]
    mov [rcx],al
    mov rax,[rsp+88]
    movss xmm0,[rsp+64+rax*4]
    call Jp2Clamp8
    mov rcx,[rsp+112]
    mov [rcx+1],al
    mov rax,[rsp+80]
    movss xmm0,[rsp+64+rax*4]
    call Jp2Clamp8
    mov rcx,[rsp+112]
    mov [rcx+2],al
    cmp qword [rsp+104],255
    je .alpha255
    mov rax,[rsp+104]
    cmp rax,[r12+JP2_ST_CSIZ]
    jae .alpha255
    movss xmm0,[rsp+64+rax*4]
    call Jp2Clamp8
    jmp .alphastore
.alpha255:
    mov eax,255
.alphastore:
    mov rcx,[rsp+112]
    mov [rcx+3],al
    inc qword [rsp+8]
    jmp .xloop
.xdone:
    mov rdx,[r12+JP2_ST_OUTW]
    shr rdx,2
    inc rdx
    call Jp2Charge
    test eax,eax
    jz .fail
    inc qword [rsp]
    jmp .yloop
.done:
    mov eax,1
    jmp .done2
.fail:
    xor eax,eax
.done2:
    add rsp,512
    pop rbx
    ret

; Jp2Clamp8(xmm0) -> eax
Jp2Clamp8:
    movss xmm1,[rel Jp2F32Half]
    addss xmm0,xmm1
    roundss xmm0,xmm0,1
    xorps xmm1,xmm1
    maxss xmm0,xmm1
    movss xmm1,[rel Jp2F32_255]
    minss xmm0,xmm1
    cvttss2si eax,xmm0
    ret
