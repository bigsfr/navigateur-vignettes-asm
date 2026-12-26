; ============================================================================
; pcxpsd.inc - decodeurs PCX et PSD/PDD/PSB (image composite) 100%
; assembleur maison, Haswell x86-64, aucune librairie, aucun appel Windows :
; fonctions pures memoire -> BGRA, meme ABI que decoders.inc/anieps.inc
; (rcx=buf, rdx=len, r8d=thumbSize ignore : sortie pleine resolution comme
; anieps.inc, r9=info ; retour 1 ok, 0 echec, 2 outCap insuffisant
; (srcW/H poses), 3 workCap insuffisant (workNeeded pose)).
; Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge). Aucune
; dependance a anieps.inc (PackBits et inflate reimplementes ici).
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (convention Win64).
; Detail (info+64) : 41 PCX (contexte = bpp|planes<<4 dans l'octet +8),
; 39 PSD (contexte = mode<<8|profondeur<<16|compression<<24) ;
; 16 outCap, 17 workCap, 33 budget depasse (BudgetCharge), comme les
; autres decodeurs. INF_FMT : 'C' PCX, 'D' PSD/PDD/PSB. INF_SCALE=1.
; Budget dur : BudgetCharge avant/apres chaque phase proportionnelle au
; travail (pixels, octets de ligne remplis/decodes, jetons RLE, symboles
; inflate) ; depassement = retour 0 detail 33, jamais de boucle non bornee
; par les unites (la deadline rdtsc de BudgetCharge borne le temps reel).
;
; PCX (en-tete 128 o, RLE par ligne/plan, palette) :
; - manuf=10, version 0..5, encoding 1 (RLE) ou 0 (brut, tolerance hors
;   spec/Pillow), xmin/ymin/xmax/ymax, bytesPerLine >= ceil(W*bpp/8)
;   (stride = bytesPerLine, spec ; Pillow utilise (W+1)&~1 et diverge si
;   bytesPerLine > W+1), W/H <= 65536, <= 64 Mpx.
; - Combinaisons : 1bpp x 1 plan (mono, bit=blanc, palette ignoree comme
;   Pillow), 1bpp x 3/4 plans (EGA planaire, index = somme bit<<plan,
;   palette 16 couleurs de l'en-tete ; Pillow diverge sur l'EGA),
;   2bpp x 1 (CGA, 4 px/octet MSB d'abord), 4bpp x 1 (16 couleurs,
;   quartet haut d'abord), 8bpp x 1 (256 couleurs, palette VGA 0x0C +
;   768 o en fin de fichier, sinon rampe de gris ; palInfo ignore comme
;   Pillow), 8bpp x 3 (RGB planaire), 8bpp x 4 (RGBA planaire, alpha
;   verbatim). Autres combinaisons refusees.
; - RLE : jeton >= 0xC0 = repetition (compteur 0 tolere = aucun octet,
;   comme Pillow), sinon litteral. L'etat de repetition traverse les
;   lignes/plans (tolerance ; les encodeurs conformes ne traversent pas,
;   Pillow echoue sur ce cas). Source epuisee avant image complete =
;   echec, jamais d'image partielle. Reliquat apres la derniere ligne
;   ignore. work : palette BGRA 1024 o + une ligne (bytesPerLine*planes).
;
; PSD/PDD/PSB (composite seulement, calques ignores via les longueurs de
; sections) :
; - Signature 8BPS, version 1 (PSD/PDD) ou 2 (PSB : longueur layer/mask
;   64 bits, compteurs RLE 32 bits), canaux 1..56, W/H <= 262144,
;   <= 64 Mpx. Sections colorModeData/imageResources/layerMask sautees
;   avec controles de bornes 64 bits.
; - Modes : 0 bitmap (profondeur 1, bit=blanc comme Pillow), 1 gris,
;   8 duotone et 7 multichannel (premier canal en gris, comme Pillow),
;   2 indexe (palette planaire R/G/B 768 o de colorModeData),
;   3 RGB, 4 CMYK (valeurs stockees inversees, R=stockeC*stockeK/255
;   arrondi, formule multiplicative Pillow).
;   9 Lab et autres modes refuses (detail 42, contexte mode).
;   Alpha : canal supplementaire utilise si present (gris/indexe 2,
;   RGB 4, CMYK 5 ; Pillow l'ignore hors RGB, divergence assumee),
;   canaux extra au-dela ignores (alpha conserve, Pillow le perd si
;   canaux > base+1).
; - Profondeurs : 1 (bitmap), 8, 16 (>>8, erreur <= 1 vs echelle ideale),
;   32 flottant BE (clamp 0..1, *255+0,5, NaN=0 ; gris/RGB/multichannel
;   seulement). CMYK 8/16, indexe 8, duotone 8/16.
; - Compression composite : 0 brut planaire par canal, 1 RLE PackBits
;   (compteurs par ligne et par canal, offsets precalcules dans work,
;   lignes decodees a la demande), 2 ZIP (zlib/inflate maison, sortie
;   planaire complete dans work, plafond 512 Mio), 3 ZIP avec prediction
;   (delta par ligne de canal, 8 bits octet par octet, 16 bits en mots
;   BE ; profondeur 32 refusee, semantique non etablie). Adler-32 du
;   flux ZIP non verifie. Donnees tronquees = echec, reliquat ignore.
; - work : palette 1024 o + (RLE : lignes des canaux utilises + offsets
;   8 o/ligne/canal utilise ; ZIP : tables inflate 8192 o + donnees
;   planaires brutes ; brut : 1024 o seulement).
; ============================================================================

; ------------------------------------------------------------------ PCX
; DecodePcxNative(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax 1/0/2/3
; Locaux : -8 buf, -16 len, -24 info, -40 W, -48 H, -56 bpp, -64 planes,
; -72 bytesPerLine, -80 octets/ligne (bpl*planes), -88 fin donnees,
; -96 pos source, -104 repetition restante, -112 valeur repetition,
; -120 categorie, -128 y, -136 x, -144 compteur jetons budget,
; -152 encoding, -160 remplissage ligne, -168 index/tmp
; Categories : 0 mono, 1 EGA planaire, 2 2bpp, 3 4bpp, 4 indexe 8,
; 5 RGB 8x3, 6 RGBA 8x4.
DecodePcxNative:
    push rbp
    mov rbp,rsp
    sub rsp,256
    push rdi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    test rcx,rcx
    jz .fail
    test r9,r9
    jz .fail0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-24]
    mov dword [rax+INF_DETAIL],41
    cmp qword [rbp-16],128
    jb .fail
    mov rcx,[rbp-8]
    cmp byte [rcx],10             ; manufacturer ZSoft
    jne .fail
    cmp byte [rcx+1],5            ; version 0..5
    ja .fail
    movzx eax,byte [rcx+2]        ; encoding
    cmp eax,1
    ja .fail
    mov [rbp-152],rax
    movzx eax,byte [rcx+3]        ; bits par plan
    mov [rbp-56],rax
    movzx eax,byte [rcx+65]       ; plans
    mov [rbp-64],rax
    ; contexte detail = 41 | (bpp | planes<<4) << 8
    mov rax,[rbp-64]
    shl rax,4
    or rax,[rbp-56]
    shl rax,8
    or rax,41
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    ; combinaison bpp x planes -> categorie
    cmp qword [rbp-56],1
    je .bpp1
    cmp qword [rbp-56],2
    je .bpp2
    cmp qword [rbp-56],4
    je .bpp4
    cmp qword [rbp-56],8
    jne .fail
    cmp qword [rbp-64],1
    je .cat4
    cmp qword [rbp-64],3
    je .cat5
    cmp qword [rbp-64],4
    jne .fail
    mov qword [rbp-120],6
    jmp .dims
.cat4:
    mov qword [rbp-120],4
    jmp .dims
.cat5:
    mov qword [rbp-120],5
    jmp .dims
.bpp1:
    cmp qword [rbp-64],1
    je .cat0
    cmp qword [rbp-64],3
    je .cat1
    cmp qword [rbp-64],4
    jne .fail
.cat1:
    mov qword [rbp-120],1
    jmp .dims
.cat0:
    mov qword [rbp-120],0
    jmp .dims
.bpp2:
    cmp qword [rbp-64],1
    jne .fail
    mov qword [rbp-120],2
    jmp .dims
.bpp4:
    cmp qword [rbp-64],1
    jne .fail
    mov qword [rbp-120],3
.dims:
    mov rcx,[rbp-8]
    movzx eax,word [rcx+4]        ; xmin
    movzx edx,word [rcx+8]        ; xmax
    cmp edx,eax
    jb .fail
    sub edx,eax
    inc edx
    mov [rbp-40],rdx              ; W
    movzx eax,word [rcx+6]        ; ymin
    movzx edx,word [rcx+10]       ; ymax
    cmp edx,eax
    jb .fail
    sub edx,eax
    inc edx
    mov [rbp-48],rdx              ; H
    cmp qword [rbp-40],65536
    ja .fail
    cmp qword [rbp-48],65536
    ja .fail
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    cmp rax,67108864              ; 64 Mpx
    ja .fail
    mov rcx,[rbp-24]
    mov edx,[rbp-40]
    mov [rcx+INF_SRCW],edx
    mov [rcx+INF_OUTW],edx
    mov edx,[rbp-48]
    mov [rcx+INF_SRCH],edx
    mov [rcx+INF_OUTH],edx
    mov dword [rcx+INF_SCALE],1
    mov dword [rcx+INF_FMT],'C'
    ; bytesPerLine >= ceil(W*bpp/8)
    mov rcx,[rbp-8]
    movzx eax,word [rcx+66]
    mov [rbp-72],rax
    mov rax,[rbp-40]
    imul rax,[rbp-56]
    add rax,7
    shr rax,3
    cmp [rbp-72],rax
    jb .fail
    mov rax,[rbp-72]
    imul rax,[rbp-64]
    mov [rbp-80],rax              ; octets par ligne complete
    ; capacite sortie
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    ; capacite work : palette 1024 + ligne
    mov rax,[rbp-80]
    add rax,1024
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_WORKSIZE]
    jbe .workok
    mov [rcx+INF_WORKNEED],rax
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    jmp .exit
.workok:
    mov rcx,[rbp-24]
    mov rdx,[rbp-40]
    imul rdx,[rbp-48]
    shr rdx,3
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    ; ---- palette BGRA dans work[0..1024)
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    cmp qword [rbp-120],4
    je .pal256
    cmp qword [rbp-120],0
    je .palmono
    cmp qword [rbp-120],5
    jae .rows                     ; RGB/RGBA : pas de palette
    ; palette 16 couleurs de l'en-tete (+16, RGB)
    xor r10d,r10d
.pal16:
    cmp r10,16
    jae .rows
    mov rcx,[rbp-8]
    lea rcx,[rcx+r10*2]
    add rcx,r10
    movzx eax,byte [rcx+18]       ; B
    movzx edx,byte [rcx+17]       ; G
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+16]       ; R
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    mov [rdi+r10*4],eax
    inc r10
    jmp .pal16
.palmono:
    mov dword [rdi],0xFF000000
    mov dword [rdi+4],0xFFFFFFFF
    jmp .rows
.pal256:
    ; palette VGA si marqueur 0x0C a len-769, sinon rampe de gris
    mov rax,[rbp-16]
    mov [rbp-88],rax              ; fin donnees (provisoire)
    cmp rax,128+769
    jb .palgray
    mov rcx,[rbp-8]
    add rcx,rax
    cmp byte [rcx-769],0x0C
    jne .palgray
    sub qword [rbp-88],769
    lea rcx,[rcx-768]             ; palette RGB 256
    xor r10d,r10d
.palvga:
    cmp r10,256
    jae .rows
    lea rax,[r10+r10*2]
    movzx eax,byte [rcx+rax+2]    ; B
    lea rdx,[r10+r10*2]
    movzx edx,byte [rcx+rdx+1]    ; G
    shl edx,8
    or eax,edx
    lea rdx,[r10+r10*2]
    movzx edx,byte [rcx+rdx]      ; R
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    mov [rdi+r10*4],eax
    inc r10
    jmp .palvga
.palgray:
    xor r10d,r10d
.palgrayloop:
    cmp r10,256
    jae .rows
    mov eax,r10d
    mov edx,r10d
    shl edx,8
    or eax,edx
    mov edx,r10d
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    mov [rdi+r10*4],eax
    inc r10
    jmp .palgrayloop
.rows:
    cmp qword [rbp-120],4
    je .dataendok
    mov rax,[rbp-16]
    mov [rbp-88],rax
.dataendok:
    mov qword [rbp-96],128        ; pos source
    mov qword [rbp-104],0         ; repetition restante
    mov qword [rbp-144],0         ; jetons depuis dernier budget
    mov qword [rbp-128],0         ; y
.yloop:
    mov rax,[rbp-128]
    cmp rax,[rbp-48]
    jae .done
    mov rcx,[rbp-24]
    mov rdx,[rbp-80]
    shr rdx,1
    mov rax,[rbp-40]
    shr rax,1
    add rdx,rax
    add rdx,64
    call BudgetCharge
    test eax,eax
    jz .fail
    ; ---- remplir la ligne work+1024, [rbp-80] octets
    cmp qword [rbp-152],0
    je .fillraw
    mov qword [rbp-160],0         ; remplissage
.fillloop:
    mov rax,[rbp-160]
    cmp rax,[rbp-80]
    jae .compose
    cmp qword [rbp-104],0
    je .token
    mov rax,[rbp-80]
    sub rax,[rbp-160]
    cmp rax,[rbp-104]
    jbe .runn
    mov rax,[rbp-104]
.runn:
    sub [rbp-104],rax
    mov rcx,rax
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    add rdi,1024
    add rdi,[rbp-160]
    add [rbp-160],rcx
    mov eax,[rbp-112]
    rep stosb
    jmp .fillloop
.token:
    mov rax,[rbp-96]
    cmp rax,[rbp-88]
    jae .fail                     ; source epuisee, image incomplete
    inc qword [rbp-144]
    cmp qword [rbp-144],8192
    jb .tokread
    mov qword [rbp-144],0
    mov rcx,[rbp-24]
    mov edx,8192
    call BudgetCharge
    test eax,eax
    jz .fail
.tokread:
    mov rcx,[rbp-8]
    add rcx,[rbp-96]
    movzx eax,byte [rcx]
    inc qword [rbp-96]
    cmp eax,0xC0
    jb .literal
    and eax,0x3F                  ; compteur (0 tolere)
    mov [rbp-104],rax
    mov rax,[rbp-96]
    cmp rax,[rbp-88]
    jae .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-96]
    movzx eax,byte [rcx]
    inc qword [rbp-96]
    mov [rbp-112],rax
    jmp .fillloop
.literal:
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,1024
    add rcx,[rbp-160]
    mov [rcx],al
    inc qword [rbp-160]
    jmp .fillloop
.fillraw:
    mov rax,[rbp-96]
    add rax,[rbp-80]
    cmp rax,[rbp-88]
    ja .fail
    mov rcx,[rbp-24]
    mov rdi,[rcx+INF_WORKPTR]
    add rdi,1024
    mov rsi,[rbp-8]
    add rsi,[rbp-96]
    mov rcx,[rbp-80]
    add [rbp-96],rcx
    push rsi
    rep movsb
    pop rsi
    ; ---- composer la ligne en BGRA
.compose:
    mov qword [rbp-136],0         ; x
.xloop:
    mov rax,[rbp-136]
    cmp rax,[rbp-40]
    jae .ynext
    mov rcx,[rbp-24]
    mov r10,[rcx+INF_WORKPTR]     ; palette @r10, ligne @r10+1024
    lea r11,[r10+1024]
    cmp qword [rbp-120],4
    je .px8
    cmp qword [rbp-120],5
    je .pxrgb
    cmp qword [rbp-120],6
    je .pxrgba
    cmp qword [rbp-120],0
    je .pxmono
    cmp qword [rbp-120],1
    je .pxega
    cmp qword [rbp-120],2
    je .px2
    ; 4bpp : quartet haut si x pair
    mov rax,[rbp-136]
    shr rax,1
    movzx eax,byte [r11+rax]
    test qword [rbp-136],1
    jnz .px4lo
    shr eax,4
.px4lo:
    and eax,15
    mov edx,[r10+rax*4]
    jmp .store
.px2:
    mov rax,[rbp-136]
    shr rax,2
    movzx eax,byte [r11+rax]
    mov ecx,[rbp-136]
    and ecx,3
    shl ecx,1
    mov edx,6
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,3
    mov edx,[r10+rax*4]
    jmp .store
.pxmono:
    mov rax,[rbp-136]
    shr rax,3
    movzx eax,byte [r11+rax]
    mov ecx,[rbp-136]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov edx,[r10+rax*4]
    jmp .store
.pxega:
    mov qword [rbp-168],0         ; index
    xor r8d,r8d                   ; plan (scratch, thumb deja consomme)
.ega:
    cmp r8,[rbp-64]
    jae .egadone
    mov rax,r8
    imul rax,[rbp-72]
    mov rcx,[rbp-136]
    shr rcx,3
    add rax,rcx
    movzx eax,byte [r11+rax]
    mov ecx,[rbp-136]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov ecx,r8d
    shl eax,cl
    or [rbp-168],rax
    inc r8
    jmp .ega
.egadone:
    mov rax,[rbp-168]
    mov edx,[r10+rax*4]
    jmp .store
.px8:
    mov rax,[rbp-136]
    movzx eax,byte [r11+rax]
    mov edx,[r10+rax*4]
    jmp .store
.pxrgb:
    mov rax,[rbp-72]
    shl rax,1
    add rax,[rbp-136]
    movzx edx,byte [r11+rax]      ; B plan 2
    mov rax,[rbp-72]
    add rax,[rbp-136]
    movzx eax,byte [r11+rax]      ; G plan 1
    shl eax,8
    or edx,eax
    mov rax,[rbp-136]
    movzx eax,byte [r11+rax]      ; R plan 0
    shl eax,16
    or edx,eax
    or edx,0xFF000000
    jmp .store
.pxrgba:
    mov rax,[rbp-72]
    lea rax,[rax+rax*2]
    add rax,[rbp-136]
    movzx edx,byte [r11+rax]      ; A plan 3
    shl edx,24
    mov rax,[rbp-72]
    shl rax,1
    add rax,[rbp-136]
    movzx eax,byte [r11+rax]      ; B
    or edx,eax
    mov rax,[rbp-72]
    add rax,[rbp-136]
    movzx eax,byte [r11+rax]      ; G
    shl eax,8
    or edx,eax
    mov rax,[rbp-136]
    movzx eax,byte [r11+rax]      ; R
    shl eax,16
    or edx,eax
.store:
    mov rax,[rbp-128]
    imul rax,[rbp-40]
    add rax,[rbp-136]
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_OUTPTR]
    mov [rcx+rax*4],edx
    inc qword [rbp-136]
    jmp .xloop
.ynext:
    inc qword [rbp-128]
    jmp .yloop
.done:
    mov eax,1
    jmp .exit
.outsmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    jmp .exit
.fail:
    xor eax,eax
.exit:
    pop rdi
    leave
    ret
.fail0:
    xor eax,eax
    pop rdi
    leave
    ret

; ------------------------------------------------------------------ PSD
; PcxPsdPackBits(rcx=src, rdx=srcLen, r8=dst, r9=dstLen) -> eax 1/0
; PackBits : en-tete signe n, 0..127 copie n+1, -127..-1 repete 1-n,
; -128 nop. Exact cote dst, reliquat src ignore (borne par srcLen).
; Preserve tout sauf rax,rcx,rdx,r8,r9,r10,r11.
PcxPsdPackBits:
    push rbp
    mov rbp,rsp
    sub rsp,48
    push rdi
    push rsi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov qword [rbp-40],0          ; pos src
    mov qword [rbp-48],0          ; pos dst
.loop:
    mov rax,[rbp-48]
    cmp rax,[rbp-32]
    jae .ok
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movsx rax,byte [rcx+rax]
    inc qword [rbp-40]
    cmp rax,-128
    je .loop
    test rax,rax
    js .repeat
    inc rax                       ; copie rax octets
    mov rcx,[rbp-40]
    add rcx,rax
    cmp rcx,[rbp-16]
    ja .fail
    mov rcx,[rbp-48]
    add rcx,rax
    cmp rcx,[rbp-32]
    ja .fail
    mov rsi,[rbp-8]
    add rsi,[rbp-40]
    mov rdi,[rbp-24]
    add rdi,[rbp-48]
    mov rcx,rax
    add [rbp-40],rax
    add [rbp-48],rax
    rep movsb
    jmp .loop
.repeat:
    neg rax
    inc rax                       ; repetitions
    mov rcx,[rbp-40]
    cmp rcx,[rbp-16]
    jae .fail
    mov rcx,[rbp-48]
    add rcx,rax
    cmp rcx,[rbp-32]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx ecx,byte [rcx]
    inc qword [rbp-40]
    mov rdi,[rbp-24]
    add rdi,[rbp-48]
    add [rbp-48],rax
    mov eax,ecx
    mov rcx,[rbp-48]
    sub rcx,rdi
    add rcx,[rbp-24]              ; rcx = repetitions (dstPos - dstDebut)
    rep stosb
    jmp .loop
.ok:
    mov eax,1
    pop rsi
    pop rdi
    leave
    ret
.fail:
    xor eax,eax
    pop rsi
    pop rdi
    leave
    ret

; Tables inflate (RFC 1951) et constantes flottantes PSD 32 bits.
section .data
psdLenBase  dw 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59
            dw 67,83,99,115,131,163,195,227,258
psdLenExtra db 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
psdDistBase dw 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513
            dw 769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
psdDistExtra db 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10
             db 11,11,12,12,13,13
psdClenOrder db 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
psdF0   dd 0.0
psdF1   dd 1.0
psdF255 dd 255.0
psdFhalf dd 0.5
section .text

; PcxPsdHuffBuild(rcx=longueurs byte[], rdx=n, r8=table) -> eax 1/0
; Table : counts dword[16] @0, symboles word[288] @64 (tries longueur
; puis symbole). Valide Kraft : sur-souscription refusee ; code incomplet
; accepte seulement si un seul symbole de longueur 1, ou table vide
; (decode echouera si elle est utilisee).
PcxPsdHuffBuild:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    xor eax,eax
    xor r10d,r10d
.zero:
    cmp r10,16
    jae .count
    mov rcx,[rbp-24]
    mov [rcx+r10*4],eax
    inc r10
    jmp .zero
.count:
    mov qword [rbp-32],0          ; total symboles
    mov qword [rbp-40],0          ; longueur max
    xor r10d,r10d
.countloop:
    cmp r10,[rbp-16]
    jae .kraft
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+r10]
    cmp eax,15
    ja .fail
    test eax,eax
    jz .countnext
    mov rcx,[rbp-24]
    inc dword [rcx+rax*4]
    inc qword [rbp-32]
    cmp rax,[rbp-40]
    jbe .countnext
    mov [rbp-40],rax
.countnext:
    inc r10
    jmp .countloop
.kraft:
    mov r10,1                     ; places restantes
    mov r11,1                     ; longueur
.kraftloop:
    cmp r11,15
    ja .kraftdone
    shl r10,1
    mov rcx,[rbp-24]
    mov eax,[rcx+r11*4]
    sub r10,rax
    js .fail                      ; sur-souscrit
    inc r11
    jmp .kraftloop
.kraftdone:
    test r10,r10
    jz .offsets                   ; code complet
    cmp qword [rbp-32],0
    je .offsets                   ; table vide toleree
    cmp qword [rbp-32],1
    jne .fail
    cmp qword [rbp-40],1
    jne .fail
.offsets:
    ; offsets par longueur a [rbp-192+len*8], len 1..15
    xor eax,eax
    mov r11,1
.offloop:
    cmp r11,15
    ja .symbols
    lea rcx,[rbp-192]
    mov [rcx+r11*8],rax
    mov rcx,[rbp-24]
    mov edx,[rcx+r11*4]
    add rax,rdx
    inc r11
    jmp .offloop
.symbols:
    xor r10d,r10d
.symloop:
    cmp r10,[rbp-16]
    jae .ok
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+r10]
    test eax,eax
    jz .symnext
    lea rcx,[rbp-192]
    mov rdx,[rcx+rax*8]
    inc qword [rcx+rax*8]
    mov rcx,[rbp-24]
    mov [rcx+rdx*2+64],r10w
.symnext:
    inc r10
    jmp .symloop
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; Macros inflate, utilisees uniquement dans PcxPsdInflate (cadre rbp
; ci-dessous, etiquette locale .fail). INF_BITS : r10d = nombre de bits
; (0..16), resultat rax, ecrase rcx/rdx/r11. INF_HUFF : r11 = table,
; resultat rax = symbole ou saut .fail, ecrase rcx/rdx/r8/r9/r10.
%macro INF_BITS 0
    %%refill:
    mov rax,[rbp-64]
    cmp rax,r10
    jae %%have
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    mov rcx,[rbp-64]
    shl rax,cl
    or [rbp-56],rax
    add qword [rbp-64],8
    jmp %%refill
    %%have:
    mov rax,[rbp-56]
    mov ecx,r10d
    mov rdx,1
    shl rdx,cl
    dec rdx
    and rax,rdx
    shr qword [rbp-56],cl
    sub [rbp-64],r10
%endmacro

%macro INF_HUFF 0
    xor r8d,r8d                   ; code
    xor r9d,r9d                   ; first
    xor r10d,r10d                 ; index
    mov qword [rbp-160],1         ; longueur
    %%loop:
    cmp qword [rbp-160],15
    ja .fail
    ; un bit
    cmp qword [rbp-64],1
    jae %%bit
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    mov rcx,[rbp-64]
    shl rax,cl
    or [rbp-56],rax
    add qword [rbp-64],8
    %%bit:
    mov rax,[rbp-56]
    and eax,1
    shr qword [rbp-56],1
    dec qword [rbp-64]
    shl r8,1
    or r8,rax                     ; code = (code<<1)|bit
    mov rax,[rbp-160]
    mov ecx,[r11+rax*4]           ; counts[len]
    mov rax,r8
    sub rax,r9
    cmp rax,rcx
    jb %%found
    add r10,rcx                   ; index += counts[len]
    add r9,rcx
    shl r9,1                      ; first = (first+counts[len])<<1
    inc qword [rbp-160]
    jmp %%loop
    %%found:
    add rax,r10
    movzx eax,word [r11+rax*2+64]
%endmacro

; PcxPsdInflate(rcx=src, rdx=srcLen, r8=dst, r9=dstLen,
;               [rsp+32]=tables (8192 o), [rsp+40]=info budget) -> eax 1/0
; Flux zlib (en-tete 2 o verifie, FDICT refuse, Adler non verifie) ou
; deflate brut si l'en-tete zlib est invalide ? Non : zlib strict, PSD
; ZIP est un flux zlib. Sortie exactement dstLen, reliquat src ignore.
; Tables : lit @0, dist @1024, clen @1536, longueurs byte[320] @2048.
; Locaux : -8 src, -16 srcLen, -24 dst, -32 dstLen, -40 tables,
; -48 pos src, -56 bitbuf, -64 bitcnt, -72 pos dst, -80 bfinal,
; -88 hlit, -96 hdist, -104 hclen, -112 i, -120 symbole, -128 longueur,
; -136 distance, -144 dernier budget dst, -152 tmp, -160 longueur code,
; -168 info
PcxPsdInflateStrict:
    mov r10d,1
    jmp PcxPsdInflateCommon
PcxPsdInflate:
    xor r10d,r10d
PcxPsdInflateCommon:
    push rbp
    mov rbp,rsp
    sub rsp,256
    push rdi
    push rsi
    mov [rbp-184],r10d           ; strict stream consumption (QNT only)
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-168],rax
    cmp qword [rbp-16],2
    jb .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx]          ; CMF
    movzx edx,byte [rcx+1]        ; FLG
    mov r10d,eax
    and r10d,15
    cmp r10d,8                    ; methode deflate
    jne .fail
    test edx,0x20                 ; FDICT
    jnz .fail
    shl eax,8
    or eax,edx
    xor edx,edx
    mov ecx,31
    div ecx
    test edx,edx
    jnz .fail                     ; controle FCHECK
    mov qword [rbp-48],2
    mov qword [rbp-56],0
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov qword [rbp-144],0
    mov qword [rbp-176],0         ; blocs depuis dernier budget
.block:
    inc qword [rbp-176]
    cmp qword [rbp-176],1024
    jb .blocktype
    mov qword [rbp-176],0
    mov rcx,[rbp-168]
    mov edx,8192
    call BudgetCharge
    test eax,eax
    jz .fail
.blocktype:
    mov r10d,1
    INF_BITS
    mov [rbp-80],rax              ; BFINAL
    mov r10d,2
    INF_BITS
    cmp eax,0
    je .stored
    cmp eax,1
    je .fixed
    cmp eax,2
    je .dynamic
    jmp .fail
.stored:
    ; aligner a l'octet : jeter bitcnt%8 bits
    mov rax,[rbp-64]
    and eax,7
    mov ecx,eax
    shr qword [rbp-56],cl
    sub [rbp-64],rax
    mov r10d,16
    INF_BITS
    mov [rbp-128],rax             ; LEN
    mov r10d,16
    INF_BITS
    not eax
    and eax,0xFFFF
    cmp rax,[rbp-128]
    jne .fail                     ; NLEN != ~LEN
    mov rax,[rbp-72]
    add rax,[rbp-128]
    cmp rax,[rbp-32]
    ja .fail
    ; copier LEN octets : d'abord les octets entiers du bitbuf
    mov qword [rbp-112],0
.storedloop:
    mov rax,[rbp-112]
    cmp rax,[rbp-128]
    jae .blockdone
    cmp qword [rbp-64],8
    jae .storedbyte
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    mov rcx,[rbp-64]
    shl rax,cl
    or [rbp-56],rax
    add qword [rbp-64],8
    jmp .storedloop
.storedbyte:
    mov rax,[rbp-56]
    mov rcx,[rbp-24]
    add rcx,[rbp-72]
    mov [rcx],al
    shr qword [rbp-56],8
    sub qword [rbp-64],8
    inc qword [rbp-72]
    inc qword [rbp-112]
    jmp .storedloop
.fixed:
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]            ; longueurs
    xor r10d,r10d
.fixedlit:
    cmp r10,288
    jae .fixeddist
    mov eax,8
    cmp r10,144
    jb .fixedset
    mov eax,9
    cmp r10,256
    jb .fixedset
    mov eax,7
    cmp r10,280
    jb .fixedset
    mov eax,8
.fixedset:
    mov [rcx+r10],al
    inc r10
    jmp .fixedlit
.fixeddist:
    xor r10d,r10d
.fixeddistloop:
    cmp r10,32
    jae .buildfixed
    mov byte [rcx+288+r10],5
    inc r10
    jmp .fixeddistloop
.buildfixed:
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]
    mov edx,288
    mov r8,[rbp-40]
    call PcxPsdHuffBuild
    test eax,eax
    jz .fail
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048+288]
    mov edx,32
    mov r8,[rbp-40]
    add r8,1024
    call PcxPsdHuffBuild
    test eax,eax
    jz .fail
    jmp .symbols
.dynamic:
    mov r10d,5
    INF_BITS
    add rax,257
    mov [rbp-88],rax              ; HLIT
    cmp rax,288
    ja .fail
    mov r10d,5
    INF_BITS
    inc rax
    mov [rbp-96],rax              ; HDIST
    cmp rax,32
    ja .fail
    mov r10d,4
    INF_BITS
    add rax,4
    mov [rbp-104],rax             ; HCLEN
    ; longueurs clen a zero (19), puis HCLEN valeurs de 3 bits
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]
    xor r10d,r10d
.clenzero:
    cmp r10,320
    jae .clenread
    mov byte [rcx+r10],0
    inc r10
    jmp .clenzero
.clenread:
    mov qword [rbp-112],0
.clenloop:
    mov rax,[rbp-112]
    cmp rax,[rbp-104]
    jae .clenbuild
    mov r10d,3
    INF_BITS
    lea rcx,[psdClenOrder]
    mov rdx,[rbp-112]
    movzx edx,byte [rcx+rdx]
    mov rcx,[rbp-40]
    mov [rcx+rdx+2048],al
    inc qword [rbp-112]
    jmp .clenloop
.clenbuild:
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]
    mov edx,19
    mov r8,[rbp-40]
    add r8,1536
    call PcxPsdHuffBuild
    test eax,eax
    jz .fail
    ; longueurs lit+dist, codes 0..15, 16 repete precedent, 17/18 zeros
    mov rax,[rbp-88]
    add rax,[rbp-96]
    mov [rbp-152],rax             ; total longueurs
    mov qword [rbp-112],0         ; i
.lenloop:
    mov rax,[rbp-112]
    cmp rax,[rbp-152]
    jae .lenbuild
    mov r11,[rbp-40]
    add r11,1536
    INF_HUFF
    cmp eax,16
    jb .lenstore
    je .lenrep
    cmp eax,17
    je .lenzero3
    cmp eax,18
    je .lenzero11
    jmp .fail
.lenstore:
    mov rcx,[rbp-40]
    mov rdx,[rbp-112]
    mov [rcx+rdx+2048],al
    inc qword [rbp-112]
    jmp .lenloop
.lenrep:
    cmp qword [rbp-112],0
    je .fail                      ; pas de precedent
    mov rcx,[rbp-40]
    mov rdx,[rbp-112]
    movzx eax,byte [rcx+rdx+2047]
    mov [rbp-120],rax             ; valeur a repeter
    mov r10d,2
    INF_BITS
    add rax,3
    jmp .lenfill
.lenzero3:
    mov qword [rbp-120],0
    mov r10d,3
    INF_BITS
    add rax,3
    jmp .lenfill
.lenzero11:
    mov qword [rbp-120],0
    mov r10d,7
    INF_BITS
    add rax,11
.lenfill:
    mov rcx,[rbp-112]
    add rcx,rax
    cmp rcx,[rbp-152]
    ja .fail
    mov rdx,rax
.lenfillloop:
    test rdx,rdx
    jz .lenloop
    mov rcx,[rbp-40]
    mov rax,[rbp-112]
    mov r10,[rbp-120]
    mov [rcx+rax+2048],r10b
    inc qword [rbp-112]
    dec rdx
    jmp .lenfillloop
.lenbuild:
    cmp qword [rbp-88],257
    jb .fail
    mov rcx,[rbp-40]
    cmp byte [rcx+2048+256],0
    je .fail                      ; pas de code fin de bloc
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]
    mov rdx,[rbp-88]
    mov r8,[rbp-40]
    call PcxPsdHuffBuild
    test eax,eax
    jz .fail
    mov rcx,[rbp-40]
    lea rcx,[rcx+2048]
    add rcx,[rbp-88]
    mov rdx,[rbp-96]
    mov r8,[rbp-40]
    add r8,1024
    call PcxPsdHuffBuild
    test eax,eax
    jz .fail
.symbols:
    ; budget par tranche de sortie
    mov rax,[rbp-72]
    sub rax,[rbp-144]
    cmp rax,65536
    jb .symread
    mov rax,[rbp-72]
    mov [rbp-144],rax
    mov rcx,[rbp-168]
    mov edx,65536
    call BudgetCharge
    test eax,eax
    jz .fail
.symread:
    mov r11,[rbp-40]
    INF_HUFF
    cmp eax,256
    jb .literal
    je .blockdone
    cmp eax,285
    ja .fail
    sub eax,257
    mov [rbp-120],rax             ; index longueur
    lea rcx,[psdLenBase]
    movzx eax,word [rcx+rax*2]
    mov [rbp-128],rax             ; longueur match
    lea rcx,[psdLenExtra]
    mov rdx,[rbp-120]
    movzx r10d,byte [rcx+rdx]
    test r10d,r10d
    jz .dist
    INF_BITS
    add [rbp-128],rax
.dist:
    mov r11,[rbp-40]
    add r11,1024
    INF_HUFF
    cmp eax,29
    ja .fail                      ; distances 30/31 invalides
    mov [rbp-120],rax
    lea rcx,[psdDistBase]
    movzx eax,word [rcx+rax*2]
    mov [rbp-136],rax             ; distance
    lea rcx,[psdDistExtra]
    mov rdx,[rbp-120]
    movzx r10d,byte [rcx+rdx]
    test r10d,r10d
    jz .copy
    INF_BITS
    add [rbp-136],rax
.copy:
    mov rax,[rbp-136]
    cmp rax,[rbp-72]
    ja .fail                      ; distance avant le debut
    test rax,rax
    jz .fail
    mov rax,[rbp-72]
    add rax,[rbp-128]
    cmp rax,[rbp-32]
    ja .fail                      ; depassement sortie
    mov rsi,[rbp-24]
    add rsi,[rbp-72]
    sub rsi,[rbp-136]
    mov rdi,[rbp-24]
    add rdi,[rbp-72]
    mov rcx,[rbp-128]
    add [rbp-72],rcx
    rep movsb                     ; recouvrement voulu (LZ77)
    jmp .symbols
.literal:
    mov rcx,[rbp-72]
    cmp rcx,[rbp-32]
    jae .fail
    mov rdx,[rbp-24]
    mov [rdx+rcx],al
    inc qword [rbp-72]
    jmp .symbols
.blockdone:
    cmp qword [rbp-80],0
    je .block
    mov rax,[rbp-72]
    cmp rax,[rbp-32]
    jne .fail                     ; sortie incomplete/surplus
    cmp dword [rbp-184],0
    je .legacyend
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jne .fail
.legacyend:
    mov rcx,[rbp-168]
    mov rdx,[rbp-72]
    sub rdx,[rbp-144]
    shr rdx,1
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    mov eax,1
    pop rsi
    pop rdi
    leave
    ret
.fail:
    xor eax,eax
    pop rsi
    pop rdi
    leave
    ret

; DecodePsdNative(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax 1/0/2/3
; Locaux : -8 buf, -16 len, -24 info, -32 W, -40 H, -48 canaux,
; -56 profondeur, -64 mode, -72 compression, -80 octets/ligne/canal,
; -88 canaux utilises, -96 canaux de base, -104 alpha present,
; -112 pos donnees composite, -120 pos colorModeData, -128 len colorMode,
; -136 workNeeded, -144 y, -152 x, -160 canal, -168 octets bruts totaux,
; -176 version, -184 categorie, -192 pos curseur sections/RLE,
; -200 compteur budget, -208..-240 pointeurs ligne canaux 0..4,
; -248..-280 echantillons canaux 4..0 (echantillon c a [rbp-280+c*8]),
; -288 tmp, -296 tmp2, -304 pos compteurs RLE, -312 taille compteur
; Categories : 0 bitmap, 1 gris (gris/duotone/multichannel), 2 indexe,
; 3 RGB, 4 CMYK.
DecodePsdNative:
    push rbp
    mov rbp,rsp
    sub rsp,384
    push rdi
    push rsi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    test rcx,rcx
    jz .fail
    test r9,r9
    jz .fail0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-24]
    mov dword [rax+INF_DETAIL],42
    cmp qword [rbp-16],26
    jb .fail
    mov rcx,[rbp-8]
    cmp dword [rcx],0x53504238    ; "8BPS"
    jne .fail
    movzx eax,word [rcx+4]
    xchg al,ah
    movzx eax,ax                  ; version BE
    mov [rbp-176],rax
    cmp eax,1
    je .verok
    cmp eax,2
    jne .fail
.verok:
    mov rcx,[rbp-8]
    movzx eax,word [rcx+12]
    xchg al,ah
    movzx eax,ax
    mov [rbp-48],rax              ; canaux
    cmp rax,1
    jb .fail
    cmp rax,56
    ja .fail
    mov eax,[rcx+14]
    bswap eax
    mov [rbp-40],rax              ; H
    mov eax,[rcx+18]
    bswap eax
    mov [rbp-32],rax              ; W
    movzx eax,word [rcx+22]
    xchg al,ah
    movzx eax,ax
    mov [rbp-56],rax              ; profondeur
    mov rcx,[rbp-8]
    movzx eax,word [rcx+24]
    xchg al,ah
    movzx eax,ax
    mov [rbp-64],rax              ; mode
    cmp qword [rbp-32],1
    jb .fail
    cmp qword [rbp-40],1
    jb .fail
    cmp qword [rbp-32],262144
    ja .fail
    cmp qword [rbp-40],262144
    ja .fail
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    cmp rax,67108864              ; 64 Mpx
    ja .fail
    mov rcx,[rbp-24]
    mov edx,[rbp-32]
    mov [rcx+INF_SRCW],edx
    mov [rcx+INF_OUTW],edx
    mov edx,[rbp-40]
    mov [rcx+INF_SRCH],edx
    mov [rcx+INF_OUTH],edx
    mov dword [rcx+INF_SCALE],1
    mov dword [rcx+INF_FMT],'D'
    ; contexte detail provisoire (compression encore inconnue)
    mov rax,[rbp-56]
    shl rax,16
    mov rcx,[rbp-64]
    shl rcx,8
    or rax,rcx
    or rax,42
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    ; ---- mode -> categorie, base, alpha, profondeurs admises
    mov qword [rbp-104],0
    cmp qword [rbp-64],0
    je .modebitmap
    cmp qword [rbp-64],1
    je .modegray
    cmp qword [rbp-64],8
    je .modeduotone
    cmp qword [rbp-64],7
    je .modemulti
    cmp qword [rbp-64],2
    je .modeindexed
    cmp qword [rbp-64],3
    je .modergb
    cmp qword [rbp-64],4
    je .modecmyk
    jmp .fail                     ; Lab (9) et inconnus refuses
.modebitmap:
    cmp qword [rbp-56],1
    jne .fail
    mov qword [rbp-184],0
    mov qword [rbp-96],1
    jmp .modeok
.modegray:
    mov qword [rbp-184],1
    mov qword [rbp-96],1
    cmp qword [rbp-48],2
    jb .depthgray
    mov qword [rbp-104],1
.depthgray:
    cmp qword [rbp-56],8
    je .modeok
    cmp qword [rbp-56],16
    je .modeok
    cmp qword [rbp-56],32
    jne .fail
    jmp .modeok
.modeduotone:
    mov qword [rbp-184],1
    mov qword [rbp-96],1
    cmp qword [rbp-56],8
    je .modeok
    cmp qword [rbp-56],16
    jne .fail
    jmp .modeok
.modemulti:
    mov qword [rbp-184],1
    mov qword [rbp-96],1
    jmp .depthgray2
.depthgray2:
    cmp qword [rbp-56],8
    je .modeok
    cmp qword [rbp-56],16
    je .modeok
    cmp qword [rbp-56],32
    jne .fail
    jmp .modeok
.modeindexed:
    cmp qword [rbp-56],8
    jne .fail
    mov qword [rbp-184],2
    mov qword [rbp-96],1
    cmp qword [rbp-48],2
    jb .modeok
    mov qword [rbp-104],1
    jmp .modeok
.modergb:
    mov qword [rbp-184],3
    mov qword [rbp-96],3
    cmp qword [rbp-48],4
    jb .depthgray2
    mov qword [rbp-104],1
    jmp .depthgray2
.modecmyk:
    mov qword [rbp-184],4
    mov qword [rbp-96],4
    cmp qword [rbp-48],5
    jb .depthcmyk
    mov qword [rbp-104],1
.depthcmyk:
    cmp qword [rbp-56],8
    je .modeok
    cmp qword [rbp-56],16
    jne .fail
.modeok:
    mov rax,[rbp-48]
    cmp rax,[rbp-96]
    jb .fail                      ; canaux < base du mode
    mov rax,[rbp-96]
    add rax,[rbp-104]
    mov [rbp-88],rax              ; canaux utilises
    ; ---- sections : colorModeData, imageResources, layerMask
    mov qword [rbp-192],26
    mov rax,[rbp-192]
    add rax,4
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-192]
    mov eax,[rcx]
    bswap eax
    mov [rbp-128],rax             ; len colorModeData
    add qword [rbp-192],4
    mov rax,[rbp-192]
    mov [rbp-120],rax             ; pos colorModeData
    add rax,[rbp-128]
    cmp rax,[rbp-16]
    ja .fail
    mov [rbp-192],rax
    mov rax,[rbp-192]
    add rax,4
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-192]
    mov eax,[rcx]
    bswap eax                     ; len imageResources
    add qword [rbp-192],4
    add rax,[rbp-192]
    cmp rax,[rbp-16]
    ja .fail
    mov [rbp-192],rax
    cmp qword [rbp-176],2
    je .layermask64
    mov rax,[rbp-192]
    add rax,4
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-192]
    mov eax,[rcx]
    bswap eax                     ; len layerMask (PSD)
    add qword [rbp-192],4
    add rax,[rbp-192]
    cmp rax,[rbp-16]
    ja .fail
    mov [rbp-192],rax
    jmp .compression
.layermask64:
    mov rax,[rbp-192]
    add rax,8
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-192]
    mov rax,[rcx]
    bswap rax                     ; len layerMask (PSB, 64 bits)
    add qword [rbp-192],8
    add rax,[rbp-192]
    cmp rax,[rbp-16]
    ja .fail
    mov [rbp-192],rax
.compression:
    mov rax,[rbp-192]
    add rax,2
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-192]
    movzx eax,word [rcx]
    xchg al,ah
    movzx eax,ax
    mov [rbp-72],rax              ; compression
    cmp rax,3
    ja .fail
    add qword [rbp-192],2
    mov rax,[rbp-192]
    mov [rbp-112],rax             ; pos donnees composite
    ; contexte detail complet
    mov rax,[rbp-72]
    shl rax,24
    mov rcx,[rbp-56]
    shl rcx,16
    or rax,rcx
    mov rcx,[rbp-64]
    shl rcx,8
    or rax,rcx
    or rax,42
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    cmp qword [rbp-72],3
    jne .compok
    cmp qword [rbp-56],32
    je .fail                      ; prediction 32 bits non etablie
.compok:
    cmp qword [rbp-184],2
    jne .rowbytes
    cmp qword [rbp-128],768
    jb .fail                      ; palette indexee absente
.rowbytes:
    cmp qword [rbp-56],1
    je .rowbits
    mov rax,[rbp-56]
    shr rax,3
    imul rax,[rbp-32]
    mov [rbp-80],rax
    jmp .rawtotal
.rowbits:
    mov rax,[rbp-32]
    add rax,7
    shr rax,3
    mov [rbp-80],rax
.rawtotal:
    mov rax,[rbp-80]
    imul rax,[rbp-40]
    imul rax,[rbp-48]
    mov [rbp-168],rax             ; octets bruts tous canaux
    ; capacite sortie
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    ; workNeeded selon compression
    cmp qword [rbp-72],1
    je .workrle
    cmp qword [rbp-72],2
    jae .workzip
    mov qword [rbp-136],1024
    jmp .workcheck
.workrle:
    mov rax,[rbp-88]
    imul rax,[rbp-80]             ; lignes canaux utilises
    mov rcx,[rbp-88]
    imul rcx,[rbp-40]
    shl rcx,3                     ; offsets 8 o par ligne utilisee
    add rax,rcx
    add rax,1024
    mov [rbp-136],rax
    jmp .workcheck
.workzip:
    cmp qword [rbp-168],536870912
    ja .fail                      ; plafond ZIP 512 Mio bruts
    mov rax,[rbp-168]
    add rax,1024+8192
    mov [rbp-136],rax
.workcheck:
    mov rax,[rbp-136]
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_WORKSIZE]
    jbe .workok
    mov [rcx+INF_WORKNEED],rax
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    jmp .exit
.workok:
    mov rcx,[rbp-24]
    mov rdx,[rbp-32]
    imul rdx,[rbp-40]
    shr rdx,3
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    ; ---- palette indexee planaire R[256] G[256] B[256] -> BGRA work
    cmp qword [rbp-184],2
    jne .prepare
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    mov rcx,[rbp-8]
    add rcx,[rbp-120]
    xor r10d,r10d
.palidx:
    cmp r10,256
    jae .prepare
    movzx eax,byte [rcx+r10+512]  ; B
    movzx edx,byte [rcx+r10+256]  ; G
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+r10]      ; R
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    mov [rdi+r10*4],eax
    inc r10
    jmp .palidx
.prepare:
    cmp qword [rbp-72],0
    je .prepraw
    cmp qword [rbp-72],1
    je .preprle
    jmp .prepzip
.prepraw:
    mov rax,[rbp-112]
    add rax,[rbp-168]
    cmp rax,[rbp-16]
    ja .fail                      ; brut tronque
    jmp .rows
.preprle:
    ; compteurs : H*canaux, BE16 (PSD) ou BE32 (PSB), puis donnees
    mov qword [rbp-312],2
    cmp qword [rbp-176],2
    jne .cntpos
    mov qword [rbp-312],4
.cntpos:
    mov rax,[rbp-112]
    mov [rbp-304],rax             ; pos compteurs
    mov rax,[rbp-48]
    imul rax,[rbp-40]
    imul rax,[rbp-312]
    add rax,[rbp-304]
    cmp rax,[rbp-16]
    ja .fail                      ; table compteurs tronquee
    mov [rbp-192],rax             ; curseur donnees lignes
    mov qword [rbp-200],0         ; compteur budget
    mov qword [rbp-160],0         ; canal
.rlec:
    mov rax,[rbp-160]
    cmp rax,[rbp-48]
    jae .rledone
    mov qword [rbp-144],0         ; y (reutilise)
.rley:
    mov rax,[rbp-144]
    cmp rax,[rbp-40]
    jae .rlecnext
    inc qword [rbp-200]
    cmp qword [rbp-200],4096
    jb .rlecount
    mov qword [rbp-200],0
    mov rcx,[rbp-24]
    mov edx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
.rlecount:
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    imul rax,[rbp-312]
    add rax,[rbp-304]
    mov rcx,[rbp-8]
    add rcx,rax
    cmp qword [rbp-312],4
    je .rlecnt32
    movzx eax,word [rcx]
    xchg al,ah
    movzx eax,ax
    jmp .rlecntok
.rlecnt32:
    mov eax,[rcx]
    bswap eax
.rlecntok:
    mov [rbp-288],rax             ; longueur ligne compressee
    mov rax,[rbp-160]
    cmp rax,[rbp-88]
    jae .rleadvance
    ; offsets[canal*H+y] = curseur, a work+1024+utilises*rowBytes
    mov rax,[rbp-24]
    mov rcx,[rax+INF_WORKPTR]
    add rcx,1024
    mov rax,[rbp-88]
    imul rax,[rbp-80]
    add rcx,rax
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    mov rdx,[rbp-192]
    mov [rcx+rax*8],rdx
.rleadvance:
    mov rax,[rbp-288]
    add [rbp-192],rax
    mov rax,[rbp-192]
    cmp rax,[rbp-16]
    ja .fail                      ; donnees RLE au-dela du fichier
    inc qword [rbp-144]
    jmp .rley
.rlecnext:
    inc qword [rbp-160]
    jmp .rlec
.rledone:
    jmp .rows
.prepzip:
    mov rcx,[rbp-8]
    add rcx,[rbp-112]
    mov rdx,[rbp-16]
    sub rdx,[rbp-112]
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    add r8,1024+8192              ; sortie planaire brute
    mov r9,[rbp-168]
    mov rax,[rbp-24]
    mov rcx,[rax+INF_WORKPTR]
    add rcx,1024                  ; tables inflate
    mov [rsp+32],rcx
    mov rax,[rbp-24]
    mov [rsp+40],rax              ; info budget
    mov rcx,[rbp-8]
    add rcx,[rbp-112]
    call PcxPsdInflate
    test eax,eax
    jz .fail
    cmp qword [rbp-72],3
    jne .rows
    ; prediction : delta par ligne de chaque canal, en place
    mov qword [rbp-160],0
.predc:
    mov rax,[rbp-160]
    cmp rax,[rbp-48]
    jae .rows
    mov qword [rbp-144],0
.predy:
    mov rax,[rbp-144]
    cmp rax,[rbp-40]
    jae .predcnext
    mov rcx,[rbp-24]
    mov rdx,[rbp-80]
    shr rdx,1
    add rdx,32
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rax,[rbp-24]
    mov r11,[rax+INF_WORKPTR]
    add r11,1024+8192
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    imul rax,[rbp-80]
    add r11,rax                   ; ligne
    cmp qword [rbp-56],16
    je .pred16
    mov r10,1
.pred8:
    cmp r10,[rbp-80]
    jae .predynext
    movzx eax,byte [r11+r10-1]
    add [r11+r10],al
    inc r10
    jmp .pred8
.pred16:
    xor r10d,r10d                 ; i octet (pas de 2)
    xor edx,edx                   ; precedent 16 bits
.pred16loop:
    cmp r10,[rbp-80]
    jae .predynext
    movzx eax,word [r11+r10]
    xchg al,ah
    movzx eax,ax
    add eax,edx
    and eax,0xFFFF
    mov edx,eax
    xchg al,ah
    mov [r11+r10],ax
    add r10,2
    jmp .pred16loop
.predynext:
    inc qword [rbp-144]
    jmp .predy
.predcnext:
    inc qword [rbp-160]
    jmp .predc
.rows:
    mov qword [rbp-144],0         ; y
.yloop:
    mov rax,[rbp-144]
    cmp rax,[rbp-40]
    jae .done
    mov rcx,[rbp-24]
    mov rdx,[rbp-32]
    shr rdx,1
    add rdx,64
    cmp qword [rbp-72],1
    jne .ycharge
    mov rax,[rbp-88]
    imul rax,[rbp-80]
    shr rax,1
    add rdx,rax                   ; decodage PackBits des lignes
.ycharge:
    call BudgetCharge
    test eax,eax
    jz .fail
    ; ---- pointeurs ligne des canaux utilises
    mov qword [rbp-160],0
.rowptrs:
    mov rax,[rbp-160]
    cmp rax,[rbp-88]
    jae .compose
    cmp qword [rbp-72],1
    je .rowrle
    cmp qword [rbp-72],2
    jae .rowzip
    ; brut : buf + dataPos + (canal*H+y)*rowBytes
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    imul rax,[rbp-80]
    add rax,[rbp-112]
    add rax,[rbp-8]
    jmp .rowstore
.rowzip:
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    imul rax,[rbp-80]
    mov rcx,[rbp-24]
    add rax,[rcx+INF_WORKPTR]
    add rax,1024+8192
    jmp .rowstore
.rowrle:
    ; decoder la ligne canal/y dans work+1024+canal*rowBytes
    mov rax,[rbp-24]
    mov rcx,[rax+INF_WORKPTR]
    add rcx,1024
    mov rax,[rbp-88]
    imul rax,[rbp-80]
    add rcx,rax                   ; base offsets
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    mov rax,[rcx+rax*8]           ; offset fichier ligne
    mov [rbp-288],rax
    mov rax,[rbp-160]
    imul rax,[rbp-40]
    add rax,[rbp-144]
    imul rax,[rbp-312]
    add rax,[rbp-304]
    mov rcx,[rbp-8]
    add rcx,rax
    cmp qword [rbp-312],4
    je .rowcnt32
    movzx eax,word [rcx]
    xchg al,ah
    movzx eax,ax
    jmp .rowcntok
.rowcnt32:
    mov eax,[rcx]
    bswap eax
.rowcntok:
    mov rdx,rax                   ; srcLen
    mov rcx,[rbp-8]
    add rcx,[rbp-288]             ; src
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    add r8,1024
    mov rax,[rbp-160]
    imul rax,[rbp-80]
    add r8,rax                    ; dst ligne
    mov [rbp-296],r8
    mov r9,[rbp-80]
    call PcxPsdPackBits
    test eax,eax
    jz .fail
    mov rax,[rbp-296]
.rowstore:
    lea rcx,[rbp-240]
    mov rdx,[rbp-160]
    mov [rcx+rdx*8],rax
    inc qword [rbp-160]
    jmp .rowptrs
.compose:
    mov qword [rbp-152],0         ; x
.xloop:
    mov rax,[rbp-152]
    cmp rax,[rbp-32]
    jae .ynext
    ; echantillons des canaux utilises -> [rbp-280+c*8]
    mov qword [rbp-160],0
.sample:
    mov rax,[rbp-160]
    cmp rax,[rbp-88]
    jae .pixel
    lea rcx,[rbp-240]
    mov r11,[rcx+rax*8]           ; ligne canal
    cmp qword [rbp-56],8
    je .s8
    cmp qword [rbp-56],16
    je .s16
    cmp qword [rbp-56],32
    je .s32
    ; profondeur 1 : bit MSB d'abord
    mov rax,[rbp-152]
    shr rax,3
    movzx eax,byte [r11+rax]
    mov ecx,[rbp-152]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    imul eax,255
    jmp .sstore
.s8:
    mov rax,[rbp-152]
    movzx eax,byte [r11+rax]
    jmp .sstore
.s16:
    mov rax,[rbp-152]
    shl rax,1
    movzx eax,byte [r11+rax]      ; octet haut BE = valeur >> 8
    jmp .sstore
.s32:
    mov rax,[rbp-152]
    shl rax,2
    mov eax,[r11+rax]
    bswap eax
    movd xmm0,eax
    ucomiss xmm0,xmm0
    jp .snan
    maxss xmm0,[psdF0]
    minss xmm0,[psdF1]
    mulss xmm0,[psdF255]
    addss xmm0,[psdFhalf]
    cvttss2si eax,xmm0
    jmp .sstore
.snan:
    xor eax,eax
.sstore:
    lea rcx,[rbp-280]
    mov rdx,[rbp-160]
    mov [rcx+rdx*8],rax
    inc qword [rbp-160]
    jmp .sample
.pixel:
    cmp qword [rbp-184],3
    je .pxrgb
    cmp qword [rbp-184],4
    je .pxcmyk
    cmp qword [rbp-184],2
    je .pxidx
    ; bitmap / gris
    mov eax,[rbp-280]
    mov edx,eax
    shl edx,8
    or eax,edx
    mov edx,[rbp-280]
    shl edx,16
    or eax,edx
    mov edx,0xFF000000
    cmp qword [rbp-104],0
    je .alpha
    mov edx,[rbp-272]             ; alpha canal 1
    shl edx,24
    jmp .alpha
.pxidx:
    mov rax,[rbp-280]
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov eax,[rcx+rax*4]
    mov edx,0xFF000000
    cmp qword [rbp-104],0
    je .alpha
    mov edx,[rbp-272]
    shl edx,24
    jmp .alpha
.pxrgb:
    mov eax,[rbp-264]             ; B canal 2
    mov edx,[rbp-272]             ; G canal 1
    shl edx,8
    or eax,edx
    mov edx,[rbp-280]             ; R canal 0
    shl edx,16
    or eax,edx
    mov edx,0xFF000000
    cmp qword [rbp-104],0
    je .alpha
    mov edx,[rbp-256]             ; alpha canal 3
    shl edx,24
    jmp .alpha
.pxcmyk:
    ; valeurs stockees inversees : R = stockeC*stockeK/255 arrondi
    ; (= 255*(1-C)*(1-K) en encres, formule Pillow), idem G, B.
    mov eax,[rbp-280]             ; stocke C
    imul eax,[rbp-256]            ; * stocke K
    lea eax,[rax+128]
    mov edx,eax
    shr edx,8
    add eax,edx
    shr eax,8
    mov [rbp-288],rax             ; R
    mov eax,[rbp-272]             ; stocke M
    imul eax,[rbp-256]
    lea eax,[rax+128]
    mov edx,eax
    shr edx,8
    add eax,edx
    shr eax,8
    mov [rbp-296],rax             ; G
    mov eax,[rbp-264]             ; stocke Y
    imul eax,[rbp-256]
    lea eax,[rax+128]
    mov edx,eax
    shr edx,8
    add eax,edx
    shr eax,8                     ; B
    mov edx,[rbp-296]
    shl edx,8
    or eax,edx
    mov edx,[rbp-288]
    shl edx,16
    or eax,edx
    mov edx,0xFF000000
    cmp qword [rbp-104],0
    je .alpha
    mov edx,[rbp-248]             ; alpha canal 4
    shl edx,24
.alpha:
    and eax,0x00FFFFFF
    or eax,edx
    mov rcx,[rbp-144]
    imul rcx,[rbp-32]
    add rcx,[rbp-152]
    mov rdx,[rbp-24]
    mov rdx,[rdx+INF_OUTPTR]
    mov [rdx+rcx*4],eax
    inc qword [rbp-152]
    jmp .xloop
.ynext:
    inc qword [rbp-144]
    jmp .yloop
.done:
    mov eax,1
    jmp .exit
.outsmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    jmp .exit
.fail:
    xor eax,eax
.exit:
    pop rsi
    pop rdi
    leave
    ret
.fail0:
    xor eax,eax
    pop rsi
    pop rdi
    leave
    ret
