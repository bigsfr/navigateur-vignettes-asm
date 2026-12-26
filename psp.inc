; ============================================================================
; psp.inc - decodeur Paint Shop Pro (PSP) 100% assembleur maison, Haswell
; x86-64, aucune librairie, aucun appel Windows : memoire -> BGRA.
; Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge et, pour le
; composite JPEG seulement, DecodeJpegNative). Meme ABI que decoders.inc :
;   DecodePspNative(rcx=buf, rdx=len, r8d=thumbSize ignore, r9=info)
;   retour eax : 1 ok, 0 echec/placeholder, 2 outCap insuffisant,
;                3 workSize insuffisant (INF_WORKNEED pose)
;   info : srcW/H = image, outW/H = image (pleine taille, comme GIF/TIFF),
;          INF_FMT='p' (PNG garde 'P'), INF_SCALE=1,
;          INF_DETAIL = 43 | contexte<<8 (39 libre apres 38=IAF RLE) ;
;          succes : contexte = route (1 couche, 2 composite miniature,
;          3 composite JPEG) ; echec : 1 signature/version, 2 attributs
;          image/dimensions, 3 marche des blocs, 4 palette, 5 couche,
;          6 canaux, 7 compression, 8 composite, 9 JPEG composite,
;          10 profondeur/plans/compression non supportes.
;          Budget depasse : octet bas 33 (BudgetCharge), jamais ecrase.
;          outCap/workCap : octet bas 16/17, contexte conserve.
;          INF_DIAG0 = nombre de couches vues, INF_DIAG1 = routes presentes
;          (bit0 couche, bit1 miniature composite, bit2 JPEG composite).
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (convention Win64).
;
; Format (specification publique PSP, recoupee octet par octet sur
; chat.psp de Jerome, 14517 o, version 5.0, 77x106, puis sur deux
; fichiers reels version 4.0 de Jerome, 2000x1454 et 1680x1050,
; 24 bits RLE, le 2026-12-25 : voir RAPPORT-PSP-V50.md) :
; - En-tete 36 o : signature 27 o "Paint Shop Pro Image File\n\x1a",
;   5 o de bourrage, major WORD, minor WORD. Blocs ensuite jusqu'a EOF.
; - Bloc : marqueur DWORD 0x004B427E ("~BK\0"), type WORD, longueur DWORD
;   (donnees seules). Champs "~FL\0" (0x004C467E) dans createur/extended.
;   Types vus/utiles : 0 attributs image, 1 createur, 2 palette,
;   3 debut des couches (sous-blocs 4), 4 couche, 5 canal, 9 miniature
;   composite, 10 donnees etendues, 16 banque composite (prefixe
;   chunkSize=8 + compte DWORD, sous-blocs 17/9/18), 17 attributs
;   composite, 18 image JPEG composite. Les autres types (selection,
;   alpha bank, tube, vecteur, style...) sont sautes par leur longueur.
; - Attributs image (chunk 46 o sur le corpus) : chunkSize DWORD,
;   largeur LONG, hauteur LONG, resolution DOUBLE, metrique BYTE,
;   compression WORD (0 aucune, 1 RLE, 2 LZ77, 3 JPEG), profondeur WORD,
;   plans WORD, couleurs DWORD, gris BYTE, taille totale DWORD,
;   couche active DWORD, couches WORD... Chat : 77x106, compression 2,
;   profondeur 8, plans 1, couleurs 256, gris 1, 1 couche. Reels v4 :
;   compression 1 (RLE), profondeur 24, plans 1 (PAS 3 : le champ
;   planeCount vaut 1 pour du 24 bits en plans R,V,B separes, c'etait
;   le bug v50 detail 43|10<<8 masque par 43|9<<8), couleurs 16777216,
;   gris 0, 1 couche. 32/48/64 bits : plans 1 acceptes aussi (en plus
;   des anciens 3/4), la classification se fait sur les canaux.
; - Palette (type 2) : chunkSize=8, compte DWORD, entrees R,G,B,0.
;   Corpus : palette de tete = rampe de gris identite ; palette miniature
;   = palette optimisee (index 1 blanc, 2 bleu, 4 rouge : ordre R,G,B prouve).
; - Couche (type 4) : chunkSize DWORD (= taille des infos couche),
;   nomLen WORD, nom, type BYTE (1 raster sur le corpus), rect couche
;   (4 LONG), rect sauvegarde (4 LONG), opacite BYTE, melange BYTE,
;   drapeaux BYTE (bit0 visible), puis masques/plages de melange dans le
;   chunk. Apres le chunk : en-tete canaux 8 o (chunkSize=8, compte
;   bitmaps WORD, compte canaux WORD) puis blocs canal type 5. Chat :
;   "Layer1", rect 0,0,77,106, opacite 255, visible, en-tete 2/2.
;   Reels v4 : "Arriere-plan" (latin-1), plein cadre, en-tete 1/3
;   (1 bitmap, 3 canaux R,V,B).
; - Canal (type 5) : chunkSize=16, longueur compressee DWORD, taille DIB
;   non compressee DWORD (9544 sur chat = 40 + palette 1024 + 77x106 ;
;   8724040 sur le reel 2000x1454 = 40 + 2000x1454x3 : ignoree), puis
;   DEUX WORD : type bitmap (bas) et type canal (haut). Bitmap : 0/5
;   donnees image, 1 transparence, 2 masque utilisateur, 3 selection
;   (ignoree), 4 masque alpha. Canal : 0 composite, 1 R, 2 V, 3 B,
;   4 A (alpha en plan). Chat : (0,0) gris, (1,0) transparence 0/255,
;   miniature (5,0) index. Reels v4 : (0,1) R, (0,2) V, (0,3) B, plans
;   2000x1454 sans bourrage, haut vers bas, ordre prouve contre la
;   miniature JPEG embarquee 200x145 (MAE ~1,9 apres reduction boite,
;   permutations/flips nettement pires). Le code v41 lisait le DWORD
;   entier (65536/131072/196608) : aucun canal reconnu. Replis gardes
;   pour les synthetiques v41 seulement, sans interferer avec le reel
;   (plans=1) : types DWORD 0,1,2(,3) avec plans>=3 = R,V,B(,A) ;
;   plans repetes type 0 = ordre DIB B,V,R(,A) ; un seul canal 24/32
;   bits = entrelace BGR/BGRA (ordre DIB, toujours non prouve).
; - Compression des canaux (celle des attributs image/composite) :
;   0 aucune (plan brut), 2 LZ77 = flux zlib/DEFLATE (78 9C sur les
;   3 canaux de chat, Adler-32 verifie, inflate maison ci-dessous ;
;   repli DEFLATE brut si l'en-tete zlib est invalide), 1 RLE : forme
;   reelle prouvee sur les v4 = compte EXACT (controle >=128 :
;   repetition controle&127 fois l'octet suivant ; controle <128 :
;   litteral controle octets), sortie pleine et source consommee au
;   octet pres sur les 6 canaux reels. Essayee en premier, replis
;   compte+1 puis PackBits a consommation exacte gardes pour les
;   synthetiques v41. 3 JPEG (composite seulement, delegue a
;   DecodeJpegNative, memes info/budget).
; - Profondeurs : 1/4/8 palette ou gris (lignes packees), 16 gris,
;   24 RVB, 32 RVBA, 16x3/48 et 64 en plans seulement. Dimensions
;   1..32768, surface <= 64 Mpx. Work : 8192 o de tables + 4*maxSurface.
;
; Choix de route (vignette) : couche unique raster visible opaque plein
; cadre = exacte (gris + alpha du masque sur chat, R,V,B sur les reels,
; meilleure que la miniature) ; sinon miniature composite (image
; aplatie), sinon JPEG composite, sinon premiere couche raster visible
; (rect pose sur canevas transparent, opacite appliquee, melange
; ignore). Chaque echec de route retombe sur la suivante, sauf budget
; (33), outCap (2) et workCap (3) qui sont immediats. Dernier recours
; seulement, si toutes les routes ont echoue : la miniature JPEG
; composite a dimensions differentes (200x145 sur le reel 2000x1454)
; est decodee telle quelle (srcW/H = image, outW/H = miniature,
; detail route 3) plutot qu'un placeholder ; si elle echoue aussi, le
; detail de la route precedente est restaure (plus de masquage 9).
; ============================================================================

; Cadre DecodePspNative, r12 = rbp pendant tout l'appel (helpers compris).
%define L_BUF       qword [r12-72]
%define L_LEN       qword [r12-80]
%define L_THUMB     qword [r12-88]
%define L_INFO      qword [r12-96]
%define L_W         qword [r12-104]
%define L_H         qword [r12-112]
%define L_IMGCOMP   qword [r12-120]
%define L_IMGBIT    qword [r12-128]
%define L_IMGPLANE  qword [r12-136]
%define L_IMGCOLORS qword [r12-144]
%define L_IMGGREY   qword [r12-152]
%define L_IMGLAYERS qword [r12-160]
%define L_VERSION   qword [r12-168]
%define L_PALPTR    qword [r12-176]
%define L_PALCNT    qword [r12-184]
%define L_LAYSTART  qword [r12-200]
%define L_LAYSTARTEND qword [r12-208]
%define L_COMPBANK  qword [r12-216]
%define L_COMPBANKEND qword [r12-224]
%define L_LAYCOUNT  qword [r12-232]
%define L_CANDPTR   qword [r12-240]
%define L_CANDEND   qword [r12-248]
%define L_FIRSTPTR  qword [r12-256]
%define L_FIRSTEND  qword [r12-264]
%define L_LAYW      qword [r12-272]
%define L_LAYH      qword [r12-280]
%define L_LAYLEFT   qword [r12-288]
%define L_LAYTOP    qword [r12-296]
%define L_LAYOPACITY qword [r12-304]
%define L_LAYFLAGS  qword [r12-312]
%define L_LAYTYPE   qword [r12-320]
%define L_LAYCHANPTR qword [r12-328]
%define L_LAYCHANEND qword [r12-336]
%define L_LAYCHANCNT qword [r12-344]
%define L_LAYBLEND  qword [r12-352]
%define L_THUMBPTR  qword [r12-368]
%define L_THUMBEND  qword [r12-376]
%define L_JPEGPTR   qword [r12-384]
%define L_JPEGEND   qword [r12-392]
%define L_JPEGDATA  qword [r12-400]
%define L_JPEGLEN   qword [r12-408]
%define L_COMPW     qword [r12-416]
%define L_COMPH     qword [r12-424]
%define L_COMPBIT   qword [r12-432]
%define L_COMPCOMP  qword [r12-440]
%define L_COMPPLANE qword [r12-448]
%define L_COMPCOLORS qword [r12-456]
%define L_COMPGREY  qword [r12-464]
%define L_COMPPALPTR qword [r12-472]
%define L_COMPPALCNT qword [r12-480]
%define L_ATTRTHUMB qword [r12-504]
%define L_ATTRJPEG  qword [r12-512]
%define L_ATTRCNT   qword [r12-520]
%define L_CURW      qword [r12-624]
%define L_CURH      qword [r12-632]
%define L_CURLEFT   qword [r12-640]
%define L_CURTOP    qword [r12-648]
%define L_CURBIT    qword [r12-656]
%define L_CURPLANE  qword [r12-664]
%define L_CURCOMP   qword [r12-672]
%define L_CURGREY   qword [r12-680]
%define L_CURPALPTR qword [r12-688]
%define L_CURPALCNT qword [r12-696]
%define L_CUROPACITY qword [r12-704]
%define L_CURAREA   qword [r12-712]
%define L_CURROW    qword [r12-720]
%define L_ROUTE     qword [r12-544]
%define L_MAXAREA   qword [r12-552]
%define L_WORKNEED  qword [r12-560]
%define L_CTX       qword [r12-576]
%define L_CHANCNT   qword [r12-592]
%define L_TMP0      qword [r12-760]
%define L_TMP1      qword [r12-768]
%define L_TMP2      qword [r12-776]
%define L_TMP3      qword [r12-784]
%define L_TMP4      qword [r12-792]
%define L_TMP5      qword [r12-800]
%define L_TMP6      qword [r12-808]
%define L_TMP7      qword [r12-816]
; Descripteurs canaux : 16 * 48 o, descripteur i a rbp-(936+i*48)
; (sous les locaux, cadre 1728), champs +0 payload, +8 payloadLen,
; +16 type, +24 role, +32 plan, +40 brutAttendu. Bug v41-v50 corrige
; le 2026-12-25 : PspDescPtr additionnait index*48, les descripteurs
; >=2 ecrasaient L_TMP*/L_CUR* (3 canaux reels passaient par chance,
; 7 canaux ou RVBA RLE cassaient).
%define PSP_DESC    936
%define PSP_FRAME   1728
%define PSP_WORKHDR 8192

section .data
; DEFLATE : bases et bits supplementaires longueurs (257..285) / distances.
pspLenBase dw 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
pspLenExtra db 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
pspDistBase dw 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
pspDistExtra db 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
pspClOrder db 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
pspSig db "Paint Shop Pro Image File",10,26
section .text

; PspSetCtx(eax=contexte) : detail = 43 | contexte<<8, sauf budget 33 deja
; pose (octet bas conserve, contexte mis a jour). Preserve tout sauf rax.
PspSetCtx:
    push rcx
    push rdx
    mov L_CTX,rax
    mov rcx,L_INFO
    mov edx,[rcx+INF_DETAIL]
    and edx,0xFF
    cmp edx,33
    je .keep33
    mov edx,43
.keep33:
    shl eax,8
    or eax,edx
    mov [rcx+INF_DETAIL],eax
    pop rdx
    pop rcx
    ret

; PspCharge(rdx=unites) -> eax 1 ok / 0 budget depasse (detail 33).
; Preserve tout sauf rax (BudgetCharge le garantit).
PspCharge:
    push rcx
    mov rcx,L_INFO
    call BudgetCharge
    pop rcx
    ret

; PspBudgetHit -> eax 1 si detail octet bas = 33.
PspBudgetHit:
    push rcx
    mov rcx,L_INFO
    movzx eax,byte [rcx+INF_DETAIL]
    cmp eax,33
    sete al
    movzx eax,al
    pop rcx
    ret

; ------------------------------------------------------------------ principal
; Locaux supplementaires : -488 mode de route, -496 routes presentes,
; -528 miniature JPEG dimensions differentes autorisee (dernier recours),
; -536 detail du premier echec couche/miniature (restaure si tout echoue,
; pour que le contexte 9 JPEG ne masque pas la vraie cause).
; Sauvegardes registres a rbp-8..-56, locaux a partir de rbp-72.
DecodePspNative:
    push rbp
    mov rbp,rsp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,PSP_FRAME
    mov rbx,rcx                   ; buf
    mov r13,rdx                   ; len
    mov r14d,r8d                  ; thumb (ignore, pleine taille)
    mov r15,r9                    ; info
    mov r12,rbp
    lea rdi,[rbp-PSP_FRAME]
    mov ecx,(PSP_FRAME-64)/8
    xor eax,eax
    rep stosq
    mov L_BUF,rbx
    mov L_LEN,r13
    mov L_THUMB,r14
    mov L_INFO,r15
    mov rcx,r15
    call BudgetInit
    mov eax,1
    call PspSetCtx                ; signature/version
    cmp L_LEN,36
    jb .fail
    ; signature exacte 27 o
    mov rsi,L_BUF
    lea rdi,[pspSig]
    mov ecx,27
    repe cmpsb
    jne .fail
    mov rax,L_BUF
    movzx eax,word [rax+32]       ; major
    mov L_VERSION,rax
    test eax,eax
    jz .fail
    cmp eax,10
    ja .fail
    mov rdx,L_LEN
    shr rdx,10
    add rdx,4096
    call PspCharge
    test eax,eax
    jz .fail
    ; ---- marche des blocs de tete
    mov L_TMP0,36                 ; pos
    mov L_TMP1,0                  ; compte blocs
.walk:
    inc L_TMP1
    cmp L_TMP1,10000
    ja .walkdone
    mov rax,L_TMP0
    add rax,10
    cmp rax,L_LEN
    ja .walkdone                  ; fin / bourrage / tronque : on juge apres
    mov edx,64
    call PspCharge
    test eax,eax
    jz .fail
    mov rax,L_BUF
    add rax,L_TMP0
    cmp dword [rax],0x004B427E    ; "~BK\0"
    jne .walkdone
    movzx eax,word [rax+4]
    mov L_TMP2,rax                ; type
    mov rax,L_BUF
    add rax,L_TMP0
    mov eax,[rax+6]
    mov L_TMP4,rax                ; longueur donnees
    mov rax,L_TMP0
    add rax,10
    mov L_TMP3,rax                ; offset donnees
    add rax,L_TMP4
    cmp rax,L_LEN
    ja .walkdone                  ; bloc tronque : routes deja vues jugees apres
    mov L_TMP5,rax                ; offset fin
    ; dispatch type
    cmp L_TMP2,0
    je .blkimage
    cmp L_TMP2,2
    je .blkpalette
    cmp L_TMP2,3
    je .blklayers
    cmp L_TMP2,16
    je .blkcomposite
    jmp .walknext
.blkimage:
    cmp L_W,0
    jne .walknext                 ; premier gagne
    mov rax,L_BUF
    add rax,L_TMP3
    mov rdx,L_BUF
    add rdx,L_TMP5
    call PspParseImageAttr
    test eax,eax
    jz .failctx2
    jmp .walknext
.blkpalette:
    cmp L_PALPTR,0
    jne .walknext
    mov rax,L_BUF
    add rax,L_TMP3
    mov rdx,L_BUF
    add rdx,L_TMP5
    call PspParsePalette
    test eax,eax
    jz .palbad                    ; palette illisible : pas fatale si gris/RVB
    mov rax,L_TMP6
    mov L_PALPTR,rax
    mov rax,L_TMP7
    mov L_PALCNT,rax
.palbad:
    jmp .walknext
.blklayers:
    cmp L_LAYSTART,0
    jne .walknext
    mov rax,L_BUF
    add rax,L_TMP3
    mov L_LAYSTART,rax
    mov rax,L_BUF
    add rax,L_TMP5
    mov L_LAYSTARTEND,rax
    jmp .walknext
.blkcomposite:
    cmp L_COMPBANK,0
    jne .walknext
    mov rax,L_BUF
    add rax,L_TMP3
    mov L_COMPBANK,rax
    mov rax,L_BUF
    add rax,L_TMP5
    mov L_COMPBANKEND,rax
.walknext:
    mov rax,L_TMP5
    mov L_TMP0,rax
    jmp .walk
.walkdone:
    call PspBudgetHit
    test eax,eax
    jnz .fail
    cmp L_W,0
    je .failctx2
    ; info de base
    mov rax,L_INFO
    mov rdx,L_W
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov rdx,L_H
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'p'
    mov eax,2
    call PspSetCtx
    ; outCap
    mov rax,L_W
    imul rax,L_H
    mov L_MAXAREA,rax
    shl rax,2
    mov rcx,L_INFO
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    ; candidats couche / composite (en-tetes seulement)
    call PspSelectLayer
    call PspParseCompositeBank
    ; diag : couches + routes presentes
    mov rax,L_INFO
    mov rcx,L_LAYCOUNT
    mov [rax+INF_DIAG0],rcx
    xor ecx,ecx
    cmp L_CANDPTR,0
    je .diag1
    or ecx,1
.diag1:
    cmp L_THUMBPTR,0
    je .diag2
    or ecx,2
.diag2:
    cmp L_JPEGPTR,0
    je .diag3
    or ecx,4
.diag3:
    mov [rax+INF_DIAG1],rcx
    mov qword [r12-496],rcx
    test ecx,ecx
    jz .failctx5
    ; surface max pour le work
    cmp L_CANDPTR,0
    je .maxcomp
    mov rax,L_LAYW
    imul rax,L_LAYH
    cmp rax,L_MAXAREA
    jbe .maxcomp
    mov L_MAXAREA,rax
.maxcomp:
    cmp L_THUMBPTR,0
    je .workchk
    cmp L_COMPW,0
    je .workchk
    mov rax,L_COMPW
    imul rax,L_COMPH
    cmp rax,L_MAXAREA
    jbe .workchk
    mov L_MAXAREA,rax
.workchk:
    mov rax,L_MAXAREA
    shl rax,2
    add rax,PSP_WORKHDR
    mov L_WORKNEED,rax
    mov rcx,L_INFO
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    ; mode de route
    mov qword [r12-488],3         ; couche seule par defaut
    cmp L_THUMBPTR,0
    je .modejpeg
    mov qword [r12-488],1         ; miniature, JPEG, couche
    jmp .modeexact
.modejpeg:
    cmp L_JPEGPTR,0
    je .modeexact
    mov qword [r12-488],2         ; JPEG, couche
.modeexact:
    ; couche unique exacte plein cadre -> couche d'abord
    cmp L_CANDPTR,0
    je .routes
    cmp L_LAYCOUNT,1
    jne .routes
    cmp L_LAYTYPE,1
    ja .routes
    test L_LAYFLAGS,1
    jz .routes
    cmp L_LAYOPACITY,255
    jne .routes
    cmp L_LAYBLEND,0
    jne .routes
    cmp L_LAYLEFT,0
    jne .routes
    cmp L_LAYTOP,0
    jne .routes
    mov rax,L_LAYW
    cmp rax,L_W
    jne .routes
    mov rax,L_LAYH
    cmp rax,L_H
    jne .routes
    mov qword [r12-488],0         ; couche, miniature, JPEG
.routes:
    cmp qword [r12-488],0
    je .seq0
    cmp qword [r12-488],1
    je .seq1
    cmp qword [r12-488],2
    je .seq2
    call .trylayer
    jmp .aftertry
.seq0:
    call .trylayer
    call .checktry
    test eax,eax
    jnz .aftertry
    call .trythumb
    call .checktry
    test eax,eax
    jnz .aftertry
    call .tryjpeg
    jmp .aftertry
.seq1:
    call .trythumb
    call .checktry
    test eax,eax
    jnz .aftertry
    call .tryjpeg
    call .checktry
    test eax,eax
    jnz .aftertry
    call .trylayer
    jmp .aftertry
.seq2:
    call .tryjpeg
    call .checktry
    test eax,eax
    jnz .aftertry
    call .trylayer
.aftertry:
    cmp eax,1
    je .success
    cmp eax,2
    je .retcode
    cmp eax,3
    je .retcode
    ; Dernier recours : miniature JPEG composite a dimensions
    ; differentes, seulement apres echec de toutes les routes et
    ; hors budget depasse. Meme dimensions = deja essayee, pas de retry.
    cmp qword [r12-528],0
    jne .failzero
    cmp L_JPEGPTR,0
    je .failzero
    call PspBudgetHit
    test eax,eax
    jnz .failzero
    call PspJpegDims
    test eax,eax
    jz .failzero
    mov rax,L_TMP6
    cmp rax,L_W
    jne .jpegfallback
    mov rax,L_TMP7
    cmp rax,L_H
    je .failzero
.jpegfallback:
    mov qword [r12-528],1
    call .tryjpeg
    cmp eax,1
    je .success
    cmp eax,2
    je .retcode
    cmp eax,3
    je .retcode
.failzero:
    call PspBudgetHit
    test eax,eax
    jnz .failzero2                ; budget 33 conserve
    cmp qword [r12-536],0
    je .failzero2
    mov rax,L_INFO
    mov rcx,[r12-536]
    mov [rax+INF_DETAIL],ecx      ; restaurer la vraie cause (couche/min.)
.failzero2:
    xor eax,eax
    jmp .retcode
.success:
    mov rax,L_INFO
    mov rdx,L_W
    mov [rax+INF_SRCW],edx
    mov rdx,L_H
    mov [rax+INF_SRCH],edx
    ; outW/H deja poses par la route (JPEG peut differer si seul recours)
    mov dword [rax+INF_FMT],'p'
    mov dword [rax+INF_SCALE],1
    ; diag PSP restaures (DecodeJpegNative ecrase INF_DIAG0/1)
    mov rcx,L_LAYCOUNT
    mov [rax+INF_DIAG0],rcx
    mov rcx,qword [r12-496]
    mov [rax+INF_DIAG1],rcx
    mov rax,L_ROUTE
    call PspSetCtx
    mov eax,1
    jmp .retcode
; .checktry(eax=rc route) -> eax 0 continuer, sinon rc a propager.
; Budget depasse ou rc 1/2/3 arretent la sequence.
.checktry:
    cmp eax,1
    je .checkdone
    cmp eax,2
    je .checkdone
    cmp eax,3
    je .checkdone
    push rax
    call PspBudgetHit
    test eax,eax
    pop rax
    jnz .checkbudget
    xor eax,eax
    ret
.checkbudget:
    xor eax,eax
    ; budget : propager un echec immediat via rc special -1 -> converti 0
    mov eax,-1
.checkdone:
    ret
.trylayer:
    cmp L_CANDPTR,0
    je .tryabsent
    mov L_ROUTE,1
    call PspRouteLayer
    jmp .savetry
.trythumb:
    cmp L_THUMBPTR,0
    je .tryabsent
    mov L_ROUTE,2
    call PspRouteThumb
    jmp .savetry
; .savetry : premier echec couche/miniature memorise dans -536.
; Preserve eax (rc route), ecrase rcx seulement.
.savetry:
    test eax,eax
    jnz .savetrydone
    cmp qword [r12-536],0
    jne .savetrydone
    mov rcx,L_INFO
    mov ecx,[rcx+INF_DETAIL]
    mov [r12-536],rcx
.savetrydone:
    ret
.tryjpeg:
    cmp L_JPEGPTR,0
    je .tryabsent
    mov L_ROUTE,3
    call PspRouteJpeg
    ret
.tryabsent:
    xor eax,eax
    ret
.failctx2:
    mov eax,2
    call PspSetCtx
    jmp .fail
.failctx5:
    mov eax,5
    call PspSetCtx
    jmp .fail
.outsmall:
    mov rax,L_INFO
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    jmp .retcode
.worksmall:
    mov rcx,L_INFO
    mov rax,L_WORKNEED
    mov [rcx+INF_WORKNEED],rax
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    jmp .retcode
.fail:
    xor eax,eax
.retcode:
    add rsp,PSP_FRAME
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    leave
    ret

; ---------------------------------------------------------- en-tetes / blocs
; PspParseImageAttr(rax=data, rdx=end) -> eax 1/0. Ne touche pas L_TMP0..5.
PspParseImageAttr:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rax
    mov [rbp-16],rdx
    sub rdx,rax
    cmp rdx,31
    jb .fail
    mov eax,[rax]                 ; chunkSize
    cmp eax,31
    jb .fail
    cmp rax,rdx
    ja .fail
    mov [rbp-24],rax              ; chunk
    mov rax,[rbp-8]
    movsxd rax,dword [rax+4]
    mov L_W,rax
    mov rax,[rbp-8]
    movsxd rax,dword [rax+8]
    mov L_H,rax
    cmp L_W,1
    jb .fail
    cmp L_W,32768
    ja .fail
    cmp L_H,1
    jb .fail
    cmp L_H,32768
    ja .fail
    mov rax,L_W
    imul rax,L_H
    cmp rax,67108864
    ja .fail
    mov rax,[rbp-8]
    movzx eax,word [rax+21]
    mov L_IMGCOMP,rax
    mov rax,[rbp-8]
    movzx eax,word [rax+23]
    mov L_IMGBIT,rax
    mov rax,[rbp-8]
    movzx eax,word [rax+25]
    mov L_IMGPLANE,rax
    mov rax,[rbp-8]
    mov eax,[rax+27]
    mov L_IMGCOLORS,rax
    mov L_IMGGREY,0
    cmp qword [rbp-24],32
    jb .layers
    mov rax,[rbp-8]
    movzx eax,byte [rax+31]
    mov L_IMGGREY,rax
.layers:
    mov L_IMGLAYERS,0
    cmp qword [rbp-24],42
    jb .ok
    mov rax,[rbp-8]
    movzx eax,word [rax+40]
    mov L_IMGLAYERS,rax
.ok:
    mov eax,1
    leave
    ret
.fail:
    mov L_W,0
    xor eax,eax
    leave
    ret

; PspParsePalette(rax=data, rdx=end) -> eax 1/0, L_TMP6=entrees, L_TMP7=compte.
PspParsePalette:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rax
    mov [rbp-16],rdx
    sub rdx,rax
    cmp rdx,8
    jb .fail
    mov eax,[rax]
    cmp eax,8
    jb .fail
    cmp rax,rdx
    ja .fail
    mov [rbp-24],rax
    mov rax,[rbp-8]
    mov eax,[rax+4]
    test eax,eax
    jz .fail
    cmp eax,256
    ja .fail
    mov L_TMP7,rax
    mov rax,[rbp-8]
    add rax,[rbp-24]
    mov L_TMP6,rax
    mov rax,L_TMP7
    shl rax,2
    add rax,L_TMP6
    cmp rax,[rbp-16]
    ja .fail
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; PspParseLayerHeader(rax=data, rdx=end) -> eax 1/0, remplit L_LAY*.
PspParseLayerHeader:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rax
    mov [rbp-16],rdx
    sub rdx,rax
    cmp rdx,6
    jb .fail
    mov eax,[rax]
    mov [rbp-24],rax              ; chunkSize infos
    mov rax,[rbp-8]
    movzx eax,word [rax+4]
    cmp eax,4096
    ja .fail
    mov [rbp-32],rax              ; nameLen
    lea rax,[rax+42]              ; 6 + nom + 36 champs minimaux
    cmp [rbp-24],rax
    jb .fail
    mov rax,[rbp-8]
    add rax,[rbp-24]
    cmp rax,[rbp-16]
    ja .fail
    mov L_LAYCHANPTR,rax
    mov rax,[rbp-16]
    mov L_LAYCHANEND,rax
    mov L_LAYCHANCNT,0
    mov rax,[rbp-8]
    add rax,6
    add rax,[rbp-32]
    mov [rbp-40],rax              ; base = type couche
    movzx eax,byte [rax]
    mov L_LAYTYPE,rax
    mov rax,[rbp-40]
    movsxd rax,dword [rax+1]
    mov L_LAYLEFT,rax
    mov rax,[rbp-40]
    movsxd rax,dword [rax+5]
    mov L_LAYTOP,rax
    mov rax,[rbp-40]
    movsxd rax,dword [rax+9]
    sub rax,L_LAYLEFT
    mov L_LAYW,rax
    mov rax,[rbp-40]
    movsxd rax,dword [rax+13]
    sub rax,L_LAYTOP
    mov L_LAYH,rax
    cmp L_LAYW,1
    jb .fail
    cmp L_LAYW,32768
    ja .fail
    cmp L_LAYH,1
    jb .fail
    cmp L_LAYH,32768
    ja .fail
    mov rax,L_LAYW
    imul rax,L_LAYH
    cmp rax,67108864
    ja .fail
    cmp L_LAYLEFT,-1000000
    jl .fail
    cmp L_LAYLEFT,1000000
    jg .fail
    cmp L_LAYTOP,-1000000
    jl .fail
    cmp L_LAYTOP,1000000
    jg .fail
    mov rax,[rbp-40]
    movzx eax,byte [rax+33]       ; opacite (apres 2 rects)
    mov L_LAYOPACITY,rax
    mov rax,[rbp-40]
    movzx eax,byte [rax+34]
    mov L_LAYBLEND,rax
    mov rax,[rbp-40]
    movzx eax,byte [rax+35]
    mov L_LAYFLAGS,rax
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; PspSelectLayer : compte les couches, choisit raster visible > raster >
; premiere, reparse son en-tete dans L_LAY*. Aucun retour.
PspSelectLayer:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov qword [rbp-8],0           ; pos
    mov qword [rbp-16],0          ; meilleure priorite
    mov L_LAYCOUNT,0
    mov L_CANDPTR,0
    mov L_CANDEND,0
    mov L_FIRSTPTR,0
    mov L_FIRSTEND,0
    cmp L_LAYSTART,0
    je .done
    mov rax,L_LAYSTART
    mov [rbp-8],rax
.loop:
    mov rax,[rbp-8]
    add rax,10
    cmp rax,L_LAYSTARTEND
    ja .finish
    mov edx,64
    call PspCharge
    test eax,eax
    jz .finish
    mov rax,[rbp-8]
    cmp dword [rax],0x004B427E
    jne .finish
    movzx eax,word [rax+4]
    mov [rbp-24],rax              ; type
    mov rax,[rbp-8]
    mov eax,[rax+6]
    mov [rbp-32],rax              ; longueur
    mov rax,[rbp-8]
    add rax,10
    mov [rbp-40],rax              ; data
    add rax,[rbp-32]
    cmp rax,L_LAYSTARTEND
    ja .finish
    mov [rbp-48],rax              ; end
    cmp qword [rbp-24],4
    jne .next
    inc L_LAYCOUNT
    cmp L_LAYCOUNT,10000
    ja .finish
    cmp L_FIRSTPTR,0
    jne .parse
    mov rax,[rbp-40]
    mov L_FIRSTPTR,rax
    mov rax,[rbp-48]
    mov L_FIRSTEND,rax
.parse:
    mov rax,[rbp-40]
    mov rdx,[rbp-48]
    call PspParseLayerHeader
    test eax,eax
    jz .prio1
    cmp L_LAYTYPE,1
    ja .prio1
    test L_LAYFLAGS,1
    jz .prio2
    mov qword [rbp-56],3
    jmp .judge
.prio2:
    mov qword [rbp-56],2
    jmp .judge
.prio1:
    mov qword [rbp-56],1
.judge:
    mov rax,[rbp-56]
    cmp rax,[rbp-16]
    jbe .next
    mov [rbp-16],rax
    mov rax,[rbp-40]
    mov L_CANDPTR,rax
    mov rax,[rbp-48]
    mov L_CANDEND,rax
.next:
    mov rax,[rbp-48]
    mov [rbp-8],rax
    jmp .loop
.finish:
    cmp L_CANDPTR,0
    je .done
    mov rax,L_CANDPTR
    mov rdx,L_CANDEND
    call PspParseLayerHeader
    test eax,eax
    jnz .done
    ; en-tete candidat illisible : garder le pointeur, la route echouera
    ; proprement (contexte 5) et retombera sur le composite.
.done:
    leave
    ret

; PspParseCompAttr(rax=data, rdx=end) -> eax 1/0, remplit L_COMP* et
; L_TMP6 = compression. Format chunk 24 o (voir en-tete du fichier).
PspParseCompAttr:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rax
    sub rdx,rax
    cmp rdx,24
    jb .fail
    mov eax,[rax]
    cmp eax,24
    jb .fail
    cmp rax,rdx
    ja .fail
    mov rax,[rbp-8]
    movsxd rax,dword [rax+4]
    mov L_COMPW,rax
    mov rax,[rbp-8]
    movsxd rax,dword [rax+8]
    mov L_COMPH,rax
    cmp L_COMPW,1
    jb .fail
    cmp L_COMPW,32768
    ja .fail
    cmp L_COMPH,1
    jb .fail
    cmp L_COMPH,32768
    ja .fail
    mov rax,L_COMPW
    imul rax,L_COMPH
    cmp rax,67108864
    ja .fail
    mov rax,[rbp-8]
    movzx eax,word [rax+12]
    mov L_COMPBIT,rax
    mov rax,[rbp-8]
    movzx eax,word [rax+14]
    mov L_COMPCOMP,rax
    mov L_TMP6,rax
    mov rax,[rbp-8]
    movzx eax,word [rax+16]
    mov L_COMPPLANE,rax
    mov rax,[rbp-8]
    mov eax,[rax+18]
    mov L_COMPCOLORS,rax
    mov rax,[rbp-8]
    movzx eax,word [rax+22]
    mov L_COMPGREY,rax
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; PspParseCompositeBank : sous-blocs 17/9/18 de la banque type 16.
PspParseCompositeBank:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov L_THUMBPTR,0
    mov L_THUMBEND,0
    mov L_JPEGPTR,0
    mov L_JPEGEND,0
    mov L_JPEGDATA,0
    mov L_JPEGLEN,0
    mov L_ATTRTHUMB,0
    mov L_ATTRJPEG,0
    mov L_ATTRCNT,0
    mov L_COMPW,0
    mov L_COMPH,0
    cmp L_COMPBANK,0
    je .done
    mov rax,L_COMPBANKEND
    sub rax,L_COMPBANK
    cmp rax,8
    jb .done
    mov rax,L_COMPBANK
    mov eax,[rax]
    cmp eax,8
    jb .done
    mov rcx,L_COMPBANKEND
    sub rcx,L_COMPBANK
    cmp rax,rcx
    ja .done
    mov rax,L_COMPBANK
    mov eax,[rax]
    add rax,L_COMPBANK
    mov [rbp-8],rax               ; pos
.loop:
    mov rax,[rbp-8]
    add rax,10
    cmp rax,L_COMPBANKEND
    ja .finish
    mov edx,64
    call PspCharge
    test eax,eax
    jz .finish
    mov rax,[rbp-8]
    cmp dword [rax],0x004B427E
    jne .finish
    movzx eax,word [rax+4]
    mov [rbp-24],rax
    mov rax,[rbp-8]
    mov eax,[rax+6]
    mov [rbp-32],rax
    mov rax,[rbp-8]
    add rax,10
    mov [rbp-40],rax
    add rax,[rbp-32]
    cmp rax,L_COMPBANKEND
    ja .finish
    mov [rbp-48],rax
    cmp qword [rbp-24],17
    je .attr
    cmp qword [rbp-24],9
    je .thumb
    cmp qword [rbp-24],18
    je .jpeg
    jmp .next
.attr:
    inc L_ATTRCNT
    mov rax,[rbp-40]
    mov rdx,[rbp-48]
    call PspParseCompAttr
    test eax,eax
    jz .next
    cmp L_TMP6,3
    je .attrjpeg
    cmp L_ATTRTHUMB,0
    jne .next
    mov rax,[rbp-40]
    mov L_ATTRTHUMB,rax
    mov rax,[rbp-48]
    mov qword [rbp-56],rax        ; fin attr miniature
    jmp .next
.attrjpeg:
    cmp L_ATTRJPEG,0
    jne .next
    mov rax,[rbp-40]
    mov L_ATTRJPEG,rax
    mov rax,[rbp-48]
    mov qword [rbp-64],rax
    jmp .next
.thumb:
    cmp L_THUMBPTR,0
    jne .next
    mov rax,[rbp-40]
    mov L_THUMBPTR,rax
    mov rax,[rbp-48]
    mov L_THUMBEND,rax
    jmp .next
.jpeg:
    cmp L_JPEGPTR,0
    jne .next
    mov rax,[rbp-40]
    mov L_JPEGPTR,rax
    mov rax,[rbp-48]
    mov L_JPEGEND,rax
.next:
    mov rax,[rbp-48]
    mov [rbp-8],rax
    jmp .loop
.finish:
    ; attributs de la miniature (ou du JPEG si pas de miniature)
    cmp L_THUMBPTR,0
    je .attrforjpeg
    cmp L_ATTRTHUMB,0
    je .attrdefault
    mov rax,L_ATTRTHUMB
    mov rdx,[rbp-56]
    call PspParseCompAttr
    test eax,eax
    jnz .jpegdata
    jmp .attrdefault
.attrforjpeg:
    cmp L_ATTRJPEG,0
    je .attrdefault
    mov rax,L_ATTRJPEG
    mov rdx,[rbp-64]
    call PspParseCompAttr
    test eax,eax
    jnz .jpegdata
.attrdefault:
    mov rax,L_W
    mov L_COMPW,rax
    mov rax,L_H
    mov L_COMPH,rax
    mov rax,L_IMGBIT
    mov L_COMPBIT,rax
    mov rax,L_IMGCOMP
    mov L_COMPCOMP,rax
    mov rax,L_IMGPLANE
    mov L_COMPPLANE,rax
    mov rax,L_IMGCOLORS
    mov L_COMPCOLORS,rax
    mov rax,L_IMGGREY
    mov L_COMPGREY,rax
.jpegdata:
    cmp L_JPEGPTR,0
    je .done
    mov rax,L_JPEGEND
    sub rax,L_JPEGPTR
    cmp rax,14
    jb .jpegdrop
    mov rax,L_JPEGPTR
    mov eax,[rax]                 ; chunkSize (14 sur le corpus)
    cmp eax,8
    jb .jpegdrop
    mov rcx,L_JPEGEND
    sub rcx,L_JPEGPTR
    cmp rax,rcx
    ja .jpegdrop
    mov [rbp-72],rax
    mov rax,L_JPEGPTR
    mov eax,[rax+4]               ; longueur JPEG
    mov L_JPEGLEN,rax
    mov rax,L_JPEGPTR
    add rax,[rbp-72]
    mov L_JPEGDATA,rax
    add rax,L_JPEGLEN
    cmp rax,L_JPEGEND
    ja .jpegdrop
    cmp L_JPEGLEN,2
    jb .jpegdrop
    jmp .done
.jpegdrop:
    mov L_JPEGPTR,0
    mov L_JPEGDATA,0
    mov L_JPEGLEN,0
.done:
    leave
    ret

; ------------------------------------------------------------- canaux/routes
; PspDescPtr(rax=index) -> rax descripteur. Preserve tout sauf rax.
PspDescPtr:
    push rcx
    mov rcx,rax
    shl rax,5                     ; index*32
    shl rcx,4                     ; index*16
    add rax,rcx                   ; index*48
    lea rcx,[r12-PSP_DESC]
    sub rcx,rax                   ; rbp-(936+index*48), sous les locaux
    mov rax,rcx
    pop rcx
    ret

; PspParseChannels(rax=pos, rdx=end, rcx=en-tete8 autorise) -> eax compte.
; Blocs non-canal sautes par longueur, octets parasites balayes (borne,
; budget) jusqu'au prochain marqueur. Descripteurs remplis (role=0).
PspParseChannels:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rax               ; pos
    mov [rbp-16],rdx              ; end
    mov [rbp-24],rcx              ; en-tete autorise
    mov qword [rbp-32],0          ; iterations
    mov qword [rbp-40],0          ; octets balayes
    mov L_CHANCNT,0
    cmp qword [rbp-24],0
    je .loop
    mov rax,[rbp-8]
    add rax,8
    cmp rax,[rbp-16]
    ja .loop
    mov rax,[rbp-8]
    cmp dword [rax],8
    jne .loop
    mov rax,[rbp-8]
    add rax,8
    cmp rax,[rbp-16]
    je .header
    cmp dword [rax],0x004B427E
    jne .loop
.header:
    mov rax,[rbp-8]
    movzx eax,word [rax+6]        ; compte canaux (word+4 = bitmaps)
    mov L_LAYCHANCNT,rax
    add qword [rbp-8],8
.loop:
    inc qword [rbp-32]
    cmp qword [rbp-32],10000
    ja .done
    cmp L_CHANCNT,16
    jae .done
    mov rax,[rbp-8]
    add rax,10
    cmp rax,[rbp-16]
    ja .done
    mov rax,[rbp-8]
    cmp dword [rax],0x004B427E
    jne .scan
    movzx eax,word [rax+4]
    mov [rbp-48],rax              ; type bloc
    mov rax,[rbp-8]
    mov eax,[rax+6]
    mov [rbp-56],rax              ; longueur
    mov rax,[rbp-8]
    add rax,10
    mov [rbp-64],rax              ; data
    add rax,[rbp-56]
    cmp rax,[rbp-16]
    ja .done                      ; bloc tronque
    mov [rbp-72],rax              ; end bloc
    cmp qword [rbp-48],5
    jne .skipblock
    ; canal : chunk, compresse, taille DIB ignoree, type
    cmp qword [rbp-56],16
    jb .skipblock
    mov rax,[rbp-64]
    mov eax,[rax]
    mov [rbp-80],rax              ; chunkSize
    cmp eax,16
    jb .skipblock
    cmp rax,[rbp-56]
    ja .skipblock
    mov rax,[rbp-64]
    mov eax,[rax+4]
    mov [rbp-88],rax              ; longueur compressee
    mov rax,[rbp-56]
    sub rax,[rbp-80]
    cmp [rbp-88],rax
    ja .skipblock
    mov rax,L_CHANCNT
    call PspDescPtr
    mov [rbp-96],rax
    mov rcx,[rbp-64]
    add rcx,[rbp-80]
    mov [rax],rcx                 ; payload
    mov rcx,[rbp-88]
    mov [rax+8],rcx               ; payloadLen
    mov rcx,[rbp-64]
    mov ecx,[rcx+12]
    mov [rax+16],rcx              ; type canal
    mov qword [rax+24],0          ; role
    mov qword [rax+32],0          ; plan
    mov qword [rax+40],0          ; brut attendu
    inc L_CHANCNT
.skipblock:
    mov rax,[rbp-72]
    mov [rbp-8],rax
    jmp .loop
.scan:
    inc qword [rbp-8]
    inc qword [rbp-40]
    cmp qword [rbp-40],1048576
    ja .done
    mov rax,[rbp-40]
    and rax,4095
    jnz .loop
    mov edx,1024
    call PspCharge
    test eax,eax
    jz .done
    jmp .loop
.done:
    mov rax,L_CHANCNT
    leave
    ret

; PspClassify -> eax 1/0 (contexte 6/10 pose en cas d'echec).
; Roles : 1 image packee/entrelacee, 2 plan image, 3 masque alpha/
; transparence, 4 masque utilisateur. Plan = octet BGRA vise.
PspClassify:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov eax,10
    call PspSetCtx
    ; combinaisons profondeur/plans supportees
    cmp L_CURBIT,1
    je .bit1248
    cmp L_CURBIT,4
    je .bit1248
    cmp L_CURBIT,8
    je .bit1248
    cmp L_CURBIT,16
    je .bit16
    cmp L_CURBIT,24
    je .bit24
    cmp L_CURBIT,32
    je .bit32
    cmp L_CURBIT,48
    je .bit48
    cmp L_CURBIT,64
    je .bit64
    jmp .fail
.bit1248:
    cmp L_CURPLANE,1
    jne .fail
    jmp .combo_ok
.bit16:
    cmp L_CURPLANE,1
    je .combo_ok
    cmp L_CURPLANE,3
    je .combo_ok
    jmp .fail
.bit24:
    cmp L_CURPLANE,1              ; reel v4 : 24 bits, plans=1
    je .combo_ok
    cmp L_CURPLANE,3
    je .combo_ok
    jmp .fail
.bit32:
    cmp L_CURPLANE,1
    je .combo_ok
    cmp L_CURPLANE,3
    je .combo_ok
    cmp L_CURPLANE,4
    je .combo_ok
    jmp .fail
.bit48:
    cmp L_CURPLANE,1
    je .combo_ok
    cmp L_CURPLANE,3
    je .combo_ok
    jmp .fail
.bit64:
    cmp L_CURPLANE,1
    je .combo_ok
    cmp L_CURPLANE,3
    je .combo_ok
    cmp L_CURPLANE,4
    je .combo_ok
    jmp .fail
.combo_ok:
    mov rax,L_CURW
    imul rax,L_CURH
    mov L_CURAREA,rax
    ; ligne packee
    mov rax,L_CURW
    imul rax,L_CURBIT
    add rax,7
    shr rax,3
    mov L_CURROW,rax
    cmp L_CHANCNT,0
    je .fail6
    ; Modes : 0 single, 1 typed DWORD v41, 2 all-data, 3 typed reel
    ; (bitmap WORD bas 0/5, canal WORD haut 1=R 2=V 3=B 4=A).
    mov qword [rbp-8],0
    cmp L_CURBIT,16
    jb .countdata
    ; typed reel : masque de presence R/V/B dans [rbp-64]
    mov qword [rbp-64],0
    mov qword [rbp-24],0
.ntloop:
    mov rax,[rbp-24]
    cmp rax,L_CHANCNT
    jae .ntdone
    call PspDescPtr
    mov rax,[rax+16]              ; bitmap | canal<<16
    mov rcx,rax
    and ecx,0xFFFF
    cmp ecx,0
    je .ntchan
    cmp ecx,5
    jne .ntnext
.ntchan:
    shr rax,16
    cmp rax,1
    jb .ntnext
    cmp rax,3
    ja .ntnext
    mov rcx,rax
    dec rcx
    mov edx,1
    shl rdx,cl                    ; bit canal-1
    or [rbp-64],rdx
.ntnext:
    inc qword [rbp-24]
    jmp .ntloop
.ntdone:
    cmp qword [rbp-64],7          ; R, V et B presents ?
    jne .oldtyped
    mov qword [rbp-8],3
    jmp .assign
.oldtyped:
    ; plans types DWORD 0,1,2(,3) v41, seulement si plans>=3 pour ne
    ; pas confondre entrelace+transparence+utilisateur (0,1,2, plans=1)
    cmp L_CURPLANE,3
    jb .countdata
    cmp L_CHANCNT,3
    jb .countdata
    xor eax,eax
    call PspDescPtr
    cmp qword [rax+16],0
    jne .countdata
    mov eax,1
    call PspDescPtr
    cmp qword [rax+16],1
    jne .countdata
    mov eax,2
    call PspDescPtr
    cmp qword [rax+16],2
    jne .countdata
    mov qword [rbp-8],1
    jmp .assign
.countdata:
    mov qword [rbp-16],0          ; compte donnees type 0/5
    mov qword [rbp-24],0          ; i
.cdloop:
    mov rax,[rbp-24]
    cmp rax,L_CHANCNT
    jae .cddone
    call PspDescPtr
    cmp qword [rax+16],0
    je .cdinc
    cmp qword [rax+16],5
    jne .cdnext
.cdinc:
    inc qword [rbp-16]
.cdnext:
    inc qword [rbp-24]
    jmp .cdloop
.cddone:
    cmp L_CURBIT,16
    jb .assign                    ; 1/4/8 : single palette/gris
    cmp qword [rbp-16],3          ; >=3 canaux donnees = plans repetes
    jb .assign
    mov qword [rbp-8],2
.assign:
    mov qword [rbp-24],0          ; i
    mov qword [rbp-32],0          ; plans assignes
    mov qword [rbp-40],0          ; image assignee (single)
    mov qword [rbp-72],0          ; masque plans typed reel assignes
.aloop:
    mov rax,[rbp-24]
    cmp rax,L_CHANCNT
    jae .adone
    call PspDescPtr
    mov [rbp-48],rax              ; desc
    mov rax,[rax+16]
    mov [rbp-56],rax              ; type
    cmp qword [rbp-8],1
    je .typed
    cmp qword [rbp-8],2
    je .alldata
    cmp qword [rbp-8],3
    je .newtyped
    ; single : premier 0/5 = image, 1/4 masque, 2 masque utilisateur
    cmp qword [rbp-56],0
    je .singleimg
    cmp qword [rbp-56],5
    je .singleimg
    cmp qword [rbp-56],1
    je .mask3
    cmp qword [rbp-56],4
    je .mask3
    cmp qword [rbp-56],2
    je .mask4
    jmp .anext
.singleimg:
    cmp qword [rbp-40],0
    jne .anext
    mov qword [rbp-40],1
    mov rax,[rbp-48]
    mov qword [rax+24],1
    jmp .anext
.typed:
    cmp qword [rbp-24],0
    je .typed0
    cmp qword [rbp-24],1
    je .typed1
    cmp qword [rbp-24],2
    je .typed2
    cmp qword [rbp-24],3
    jne .typedmask
    cmp qword [rbp-56],3
    jne .typedmask
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov qword [rax+32],3          ; A
    inc qword [rbp-32]
    jmp .anext
.typed0:
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov qword [rax+32],2          ; R
    inc qword [rbp-32]
    jmp .anext
.typed1:
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov qword [rax+32],1          ; V
    inc qword [rbp-32]
    jmp .anext
.typed2:
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov qword [rax+32],0          ; B
    inc qword [rbp-32]
    jmp .anext
.typedmask:
    cmp qword [rbp-56],4
    je .mask3
    jmp .anext
.newtyped:
    mov rax,[rbp-56]
    mov rcx,rax
    and ecx,0xFFFF                ; bitmap
    cmp ecx,0
    je .ntplane
    cmp ecx,5
    je .ntplane
    cmp ecx,1
    je .mask3                     ; transparence
    cmp ecx,4
    je .mask3                     ; masque alpha
    cmp ecx,2
    je .mask4                     ; masque utilisateur
    jmp .anext                    ; selection et autres : ignores
.ntplane:
    shr rax,16                    ; canal 1=R 2=V 3=B 4=A
    cmp rax,1
    jb .anext
    cmp rax,4
    ja .anext
    mov rcx,rax
    dec rcx
    mov edx,1
    shl rdx,cl
    test [rbp-72],rdx
    jnz .anext                    ; doublon : premier gagne
    or [rbp-72],rdx
    cmp rax,4
    je .ntalpha
    mov rcx,3
    sub rcx,rax                   ; R->2, V->1, B->0 (octet BGRA)
    jmp .ntstore
.ntalpha:
    mov ecx,3                     ; A -> octet 3
.ntstore:
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov [rax+32],rcx
    inc qword [rbp-32]
    jmp .anext
.alldata:
    cmp qword [rbp-56],0
    je .allplane
    cmp qword [rbp-56],5
    je .allplane
    cmp qword [rbp-56],1
    je .mask3
    cmp qword [rbp-56],4
    je .mask3
    cmp qword [rbp-56],2
    je .mask4
    jmp .anext
.allplane:
    mov eax,3                     ; 16/24/48 : 3 plans
    cmp L_CURBIT,32
    je .allcap4
    cmp L_CURBIT,64
    jne .allneed
.allcap4:
    mov eax,4                     ; 32/64 : 4e plan alpha possible
.allneed:
    cmp [rbp-32],rax
    jae .anext
    mov rax,[rbp-48]
    mov qword [rax+24],2
    mov rcx,[rbp-32]
    mov [rax+32],rcx              ; ordre DIB B,V,R,A
    inc qword [rbp-32]
    jmp .anext
.mask3:
    mov rax,[rbp-48]
    mov qword [rax+24],3
    jmp .anext
.mask4:
    mov rax,[rbp-48]
    mov qword [rax+24],4
.anext:
    inc qword [rbp-24]
    jmp .aloop
.adone:
    cmp qword [rbp-8],0
    je .chksingle
    cmp qword [rbp-32],3
    jb .fail6
    jmp .expected
.chksingle:
    cmp qword [rbp-40],0
    je .fail6
    cmp L_CURBIT,48
    jae .fail10                   ; 48/64 entrelace non supporte
    cmp L_CURBIT,16
    jne .expected
    cmp L_CURPLANE,3
    je .fail10                    ; 16x3 entrelace non supporte
.expected:
    mov qword [rbp-24],0
.eloop:
    mov rax,[rbp-24]
    cmp rax,L_CHANCNT
    jae .ok
    call PspDescPtr
    mov [rbp-48],rax
    mov rax,[rax+24]
    test rax,rax
    jz .enext
    cmp rax,1
    je .exp1
    cmp rax,2
    je .exp2
    mov rax,L_CURAREA             ; masques
    jmp .expset
.exp1:
    cmp L_CURBIT,8
    jbe .exppacked
    cmp L_CURBIT,16
    je .exp16
    cmp L_CURBIT,24
    je .exp24
    mov rax,L_CURAREA
    shl rax,2
    jmp .expset
.exppacked:
    mov rax,L_CURROW
    imul rax,L_CURH
    jmp .expset
.exp16:
    mov rax,L_CURAREA
    shl rax,1
    jmp .expset
.exp24:
    mov rax,L_CURAREA
    lea rax,[rax+rax*2]
    jmp .expset
.exp2:
    mov rax,L_CURAREA
    cmp L_CURBIT,16
    je .exp2x2
    cmp L_CURBIT,48
    jae .exp2x2
    jmp .expset
.exp2x2:
    shl rax,1
.expset:
    mov rcx,[rbp-48]
    mov [rcx+40],rax
.enext:
    inc qword [rbp-24]
    jmp .eloop
.ok:
    mov eax,1
    leave
    ret
.fail6:
    mov eax,6
    call PspSetCtx
    xor eax,eax
    leave
    ret
.fail10:
    mov eax,10
    call PspSetCtx
.fail:
    xor eax,eax
    leave
    ret

; PspRouteLayer -> eax 1/0
PspRouteLayer:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov rax,L_CANDPTR
    mov rdx,L_CANDEND
    call PspParseLayerHeader
    test eax,eax
    jz .fail5
    cmp L_LAYTYPE,1
    ja .fail5                     ; vecteur/ajustement : pas de raster ici
    mov rax,L_LAYW
    mov L_CURW,rax
    mov rax,L_LAYH
    mov L_CURH,rax
    mov rax,L_LAYLEFT
    mov L_CURLEFT,rax
    mov rax,L_LAYTOP
    mov L_CURTOP,rax
    mov rax,L_LAYOPACITY
    mov L_CUROPACITY,rax
    mov rax,L_IMGBIT
    mov L_CURBIT,rax
    mov rax,L_IMGPLANE
    mov L_CURPLANE,rax
    mov rax,L_IMGCOMP
    mov L_CURCOMP,rax
    mov rax,L_IMGGREY
    mov L_CURGREY,rax
    mov rax,L_PALPTR
    mov L_CURPALPTR,rax
    mov rax,L_PALCNT
    mov L_CURPALCNT,rax
    mov rax,L_LAYCHANPTR
    mov rdx,L_LAYCHANEND
    mov ecx,1
    call PspParseChannels
    test eax,eax
    jz .fail6
    call PspClassify
    test eax,eax
    jz .fail
    call PspCompose
    leave
    ret
.fail5:
    mov eax,5
    call PspSetCtx
    xor eax,eax
    leave
    ret
.fail6:
    mov eax,6
    call PspSetCtx
.fail:
    xor eax,eax
    leave
    ret

; PspRouteThumb -> eax 1/0 (miniature composite, palette propre si presente)
PspRouteThumb:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov L_COMPPALPTR,0
    mov L_COMPPALCNT,0
    mov rax,L_THUMBEND
    sub rax,L_THUMBPTR
    cmp rax,8
    jb .fail8
    mov rax,L_THUMBPTR
    mov eax,[rax]                 ; chunkSize prefixe (8 sur le corpus)
    cmp eax,8
    jb .noprefix
    mov rcx,L_THUMBEND
    sub rcx,L_THUMBPTR
    cmp rax,rcx
    ja .noprefix
    mov [rbp-8],rax
    mov rax,L_THUMBPTR
    add rax,[rbp-8]
    mov [rbp-16],rax              ; pos sous-blocs
    jmp .palloop
.noprefix:
    mov rax,L_THUMBPTR
    mov [rbp-16],rax
.palloop:
    mov rax,[rbp-16]
    add rax,10
    cmp rax,L_THUMBEND
    ja .paldone
    mov rax,[rbp-16]
    cmp dword [rax],0x004B427E
    jne .paldone
    movzx eax,word [rax+4]
    mov [rbp-24],rax
    mov rax,[rbp-16]
    mov eax,[rax+6]
    mov [rbp-32],rax
    mov rax,[rbp-16]
    add rax,10
    mov [rbp-40],rax
    add rax,[rbp-32]
    cmp rax,L_THUMBEND
    ja .paldone
    mov [rbp-48],rax
    cmp qword [rbp-24],2
    jne .palnext
    cmp L_COMPPALPTR,0
    jne .palnext
    mov rax,[rbp-40]
    mov rdx,[rbp-48]
    call PspParsePalette
    test eax,eax
    jz .palnext
    mov rax,L_TMP6
    mov L_COMPPALPTR,rax
    mov rax,L_TMP7
    mov L_COMPPALCNT,rax
.palnext:
    mov rax,[rbp-48]
    mov [rbp-16],rax
    jmp .palloop
.paldone:
    mov rax,L_COMPW
    mov L_CURW,rax
    mov rax,L_COMPH
    mov L_CURH,rax
    cmp L_CURW,1
    jb .fail8
    cmp L_CURH,1
    jb .fail8
    mov L_CURLEFT,0
    mov L_CURTOP,0
    mov L_CUROPACITY,255
    mov rax,L_COMPBIT
    mov L_CURBIT,rax
    mov rax,L_COMPPLANE
    mov L_CURPLANE,rax
    mov rax,L_COMPCOMP
    mov L_CURCOMP,rax
    mov rax,L_COMPGREY
    mov L_CURGREY,rax
    mov rax,L_COMPPALPTR
    test rax,rax
    jnz .palown
    mov rax,L_PALPTR
    mov L_CURPALPTR,rax
    mov rax,L_PALCNT
    mov L_CURPALCNT,rax
    jmp .chans
.palown:
    mov L_CURPALPTR,rax
    mov rax,L_COMPPALCNT
    mov L_CURPALCNT,rax
.chans:
    ; canaux : depuis le debut des sous-blocs (palette sautee par le parseur)
    mov rax,L_THUMBPTR
    mov ecx,[rax]
    cmp ecx,8
    jb .chanstart0
    mov rax,L_THUMBEND
    sub rax,L_THUMBPTR
    cmp rcx,rax
    ja .chanstart0
    mov rax,L_THUMBPTR
    add rax,rcx
    jmp .chanparse
.chanstart0:
    mov rax,L_THUMBPTR
.chanparse:
    mov rdx,L_THUMBEND
    xor ecx,ecx
    call PspParseChannels
    test eax,eax
    jz .fail6
    call PspClassify
    test eax,eax
    jz .fail
    call PspCompose
    leave
    ret
.fail8:
    mov eax,8
    call PspSetCtx
    xor eax,eax
    leave
    ret
.fail6:
    mov eax,6
    call PspSetCtx
.fail:
    xor eax,eax
    leave
    ret

; PspJpegDims -> eax 1/0, L_TMP6=largeur SOF, L_TMP7=hauteur SOF.
; Balayage marqueurs borne, sans entropy (SOF avant SOS dans un JFIF).
PspJpegDims:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov qword [rbp-8],0           ; pos
    mov qword [rbp-16],0          ; iterations
    cmp L_JPEGLEN,4
    jb .fail
    mov rax,L_JPEGDATA
    cmp word [rax],0xD8FF
    jne .fail
    mov qword [rbp-8],2
.loop:
    inc qword [rbp-16]
    cmp qword [rbp-16],10000
    ja .fail
    mov rax,[rbp-8]
    add rax,4
    cmp rax,L_JPEGLEN
    ja .fail
    mov rax,L_JPEGDATA
    add rax,[rbp-8]
    cmp byte [rax],0xFF
    jne .fail
    movzx eax,byte [rax+1]
    mov [rbp-24],rax              ; marqueur
    cmp eax,0xD9
    je .fail
    cmp eax,0xDA
    je .fail                      ; SOS sans SOF
    cmp eax,0x01
    je .standalone
    cmp eax,0xD0
    jb .segment
    cmp eax,0xD8
    jbe .standalone
.segment:
    mov rax,L_JPEGDATA
    add rax,[rbp-8]
    movzx eax,byte [rax+2]
    shl eax,8
    mov rcx,L_JPEGDATA
    add rcx,[rbp-8]
    movzx ecx,byte [rcx+3]
    or eax,ecx
    mov [rbp-32],rax              ; longueur segment (inclut les 2 o)
    cmp eax,2
    jb .fail
    mov rax,[rbp-8]
    add rax,2
    add rax,[rbp-32]
    cmp rax,L_JPEGLEN
    ja .fail
    ; SOF0/1/2 (C0,C1,C2) seulement pour les dimensions
    cmp qword [rbp-24],0xC0
    jb .nextseg
    cmp qword [rbp-24],0xC2
    ja .nextseg
    cmp qword [rbp-32],7
    jb .fail
    mov rax,L_JPEGDATA
    add rax,[rbp-8]
    movzx eax,byte [rax+5]
    shl eax,8
    mov rcx,L_JPEGDATA
    add rcx,[rbp-8]
    movzx ecx,byte [rcx+6]
    or eax,ecx
    mov L_TMP7,rax                ; hauteur
    mov rax,L_JPEGDATA
    add rax,[rbp-8]
    movzx eax,byte [rax+7]
    shl eax,8
    mov rcx,L_JPEGDATA
    add rcx,[rbp-8]
    movzx ecx,byte [rcx+8]
    or eax,ecx
    mov L_TMP6,rax                ; largeur
    test eax,eax
    jz .fail
    cmp L_TMP7,0
    je .fail
    mov eax,1
    leave
    ret
.nextseg:
    mov rax,[rbp-32]
    add rax,2
    add [rbp-8],rax
    jmp .loop
.standalone:
    add qword [rbp-8],2
    jmp .loop
.fail:
    xor eax,eax
    leave
    ret

; PspRouteJpeg -> eax 1/0/2/3 (delegation DecodeJpegNative)
PspRouteJpeg:
    push rbp
    mov rbp,rsp
    sub rsp,64
    call PspJpegDims
    test eax,eax
    jz .fail9
    mov rax,L_TMP6
    cmp rax,L_W
    jne .mismatch
    mov rax,L_TMP7
    cmp rax,L_H
    je .decode
.mismatch:
    ; dimensions differentes : seulement si aucune autre route presente,
    ; ou en dernier recours apres echec de toutes les routes (-528)
    cmp qword [r12-528],0
    jne .decode
    mov rax,qword [r12-496]
    and rax,3                     ; couche ou miniature presentes ?
    jnz .defer                    ; report, pas un echec : pas de ctx 9
.decode:
    mov rcx,L_JPEGDATA
    mov rdx,L_JPEGLEN
    mov r8,L_THUMB
    mov r9,L_INFO
    call DecodeJpegNative
    cmp eax,1
    je .ok
    cmp eax,2
    je .propagate
    cmp eax,3
    je .propagate
    mov eax,9
    call PspSetCtx                ; conserve 33 si budget
    xor eax,eax
    leave
    ret
.ok:
    ; outW/H poses par le decodeur JPEG (egaux a l'image sauf seul recours)
    mov eax,1
    leave
    ret
.propagate:
    leave
    ret
.fail9:
    mov eax,9
    call PspSetCtx
    xor eax,eax
    leave
    ret
.defer:
    xor eax,eax
    leave
    ret

; PspMul255(eax=a, edx=m) -> eax = (a*m+127)/255 exact pour a,m <= 255.
; Preserve tout sauf rax,rdx.
PspMul255:
    imul eax,edx
    add eax,128
    mov edx,eax
    shr edx,8
    add eax,edx
    shr eax,8
    ret

; PspWorkBuf -> rax = workPtr + PSP_WORKHDR. Preserve tout sauf rax.
PspWorkBuf:
    push rcx
    mov rcx,L_INFO
    mov rax,[rcx+INF_WORKPTR]
    add rax,PSP_WORKHDR
    pop rcx
    ret

; PspDecodeChannel(rax=desc) -> eax 1/0. Decompresse dans le work buffer.
PspDecodeChannel:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rax
    mov rdx,[rax+8]
    shr rdx,1
    mov rax,[rbp-8]
    mov rax,[rax+40]
    shr rax,1
    add rdx,rax
    add rdx,4096
    call PspCharge
    test eax,eax
    jz .fail
    cmp L_CURCOMP,0
    je .none
    cmp L_CURCOMP,1
    je .rle
    cmp L_CURCOMP,2
    je .lz77
    mov eax,10
    call PspSetCtx
    jmp .fail
.none:
    mov rax,[rbp-8]
    mov rax,[rax+8]
    mov rcx,[rbp-8]
    cmp rax,[rcx+40]
    jb .fail7
    push rsi
    push rdi
    mov rax,[rbp-8]
    mov rsi,[rax]
    call PspWorkBuf
    mov rdi,rax
    mov rax,[rbp-8]
    mov rcx,[rax+40]
    rep movsb
    pop rdi
    pop rsi
    mov eax,1
    leave
    ret
.rle:
    mov qword [rbp-16],0          ; essai RLE : 0->mode1 reel, 1->mode0, 2->PackBits
.rleloop:
    cmp qword [rbp-16],3
    jae .fail7
    mov rax,[rbp-16]
    cmp rax,2
    je .rlemode                   ; essai 2 = mode 2 PackBits
    xor rax,1                     ; essai 0 = mode 1 (reel), essai 1 = mode 0
.rlemode:
    mov L_TMP0,rax
    mov rax,[rbp-8]
    mov rcx,[rax]
    mov rdx,[rax+8]
    call PspWorkBuf
    mov r8,rax
    mov rax,[rbp-8]
    mov r9,[rax+40]
    call PspRleExpand
    test eax,eax
    jnz .ok
    call PspBudgetHit
    test eax,eax
    jnz .fail
    inc qword [rbp-16]
    jmp .rleloop
.lz77:
    mov rax,[rbp-8]
    mov rcx,[rax]
    mov rdx,[rax+8]
    call PspWorkBuf
    mov r8,rax
    mov rax,[rbp-8]
    mov r9,[rax+40]
    call PspInflateZlib
    test eax,eax
    jnz .ok
    call PspBudgetHit
    test eax,eax
    jnz .fail
    jmp .fail7
.ok:
    mov eax,1
    leave
    ret
.fail7:
    mov eax,7
    call PspSetCtx
.fail:
    xor eax,eax
    leave
    ret

; PspCompose -> eax 1/0. Canevas image transparent, rect courant pose,
; canaux image puis masques, opacite en dernier.
PspCompose:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov rdx,L_CURAREA
    shr rdx,1
    add rdx,8192
    call PspCharge
    test eax,eax
    jz .fail
    ; canevas transparent
    push rdi
    mov rax,L_INFO
    mov rdi,[rax+INF_OUTPTR]
    mov rcx,L_W
    imul rcx,L_H
    shl rcx,2
    xor eax,eax
    rep stosb
    pop rdi
    ; rect courant : alpha 255 (les masques/alpha corrigeront)
    mov qword [rbp-40],0          ; y
.filly:
    mov rax,[rbp-40]
    cmp rax,L_CURH
    jae .filldone
    mov qword [rbp-32],0          ; x
.fillx:
    mov rax,[rbp-32]
    cmp rax,L_CURW
    jae .fillnexty
    call .destptr                 ; rax = dest ou 0 si hors canevas
    test rax,rax
    jz .fillnextx
    mov dword [rax],0xFF000000
.fillnextx:
    inc qword [rbp-32]
    jmp .fillx
.fillnexty:
    inc qword [rbp-40]
    jmp .filly
.filldone:
    mov qword [rbp-8],0           ; passe 0 image, 1 masques
.passloop:
    cmp qword [rbp-8],2
    jae .opacity
    mov qword [rbp-16],0          ; index descripteur
.descloop:
    mov rax,[rbp-16]
    cmp rax,L_CHANCNT
    jae .passnext
    call PspDescPtr
    mov [rbp-24],rax
    mov rax,[rax+24]              ; role
    test rax,rax
    jz .descnext
    cmp qword [rbp-8],0
    je .passimg
    cmp rax,3
    jb .descnext
    jmp .decode
.passimg:
    cmp rax,3
    jae .descnext
.decode:
    mov rax,[rbp-24]
    call PspDecodeChannel
    test eax,eax
    jz .fail
    call PspWorkBuf
    mov [rbp-48],rax              ; src decompresse
    ; alpha tout-zero (32 bits entrelace / plan alpha) = opaque
    mov qword [rbp-96],0          ; drapeau alpha a ignorer
    mov rax,[rbp-24]
    cmp qword [rax+24],1
    jne .chkplanealpha
    cmp L_CURBIT,32
    jne .convert
    mov qword [rbp-104],0
.alphascan:
    mov rax,[rbp-104]
    cmp rax,L_CURAREA
    jae .alphaallzero
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax*4+3]
    test eax,eax
    jnz .convert
    inc qword [rbp-104]
    jmp .alphascan
.alphaallzero:
    mov qword [rbp-96],1
    jmp .convert
.chkplanealpha:
    mov rax,[rbp-24]
    cmp qword [rax+24],2
    jne .convert
    cmp qword [rax+32],3
    jne .convert
    mov qword [rbp-104],0
.palphascan:
    mov rax,[rbp-104]
    cmp rax,L_CURAREA
    jae .descnext                 ; plan alpha tout-zero : opaque, sauter
    mov rcx,[rbp-48]
    cmp L_CURBIT,48
    jae .palpha16
    movzx eax,byte [rcx+rax]
    jmp .palphatest
.palpha16:
    movzx eax,word [rcx+rax*2]
.palphatest:
    test eax,eax
    jnz .convert
    inc qword [rbp-104]
    jmp .palphascan
.convert:
    mov qword [rbp-40],0          ; y
.convy:
    mov rax,[rbp-40]
    cmp rax,L_CURH
    jae .descnext
    mov qword [rbp-32],0          ; x
.convx:
    mov rax,[rbp-32]
    cmp rax,L_CURW
    jae .convnexty
    call .destptr
    test rax,rax
    jz .convnextx
    mov [rbp-56],rax              ; dest
    mov rax,[rbp-24]
    mov rax,[rax+24]
    cmp rax,3
    jae .convmask
    cmp rax,2
    je .convplane
    ; role 1
    cmp L_CURBIT,8
    jbe .convpacked
    cmp L_CURBIT,16
    je .convgrey16
    cmp L_CURBIT,24
    je .conv24
    ; 32 entrelace BGRA
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    mov rcx,[rbp-48]
    mov eax,[rcx+rax*4]
    cmp qword [rbp-96],0
    je .store32
    or eax,0xFF000000
.store32:
    mov rcx,[rbp-56]
    mov [rcx],eax
    jmp .convnextx
.conv24:
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    lea rax,[rax+rax*2]
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax]
    mov [rbp-88],rax              ; B
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    lea rax,[rax+rax*2]
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax+1]
    mov [rbp-80],rax              ; V
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    lea rax,[rax+rax*2]
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax+2]
    mov [rbp-72],rax              ; R
    jmp .storebgr
.convgrey16:
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    mov rcx,[rbp-48]
    movzx eax,word [rcx+rax*2]
    shr eax,8
    mov [rbp-72],rax
    mov [rbp-80],rax
    mov [rbp-88],rax
    jmp .storebgr
.convpacked:
    cmp L_CURBIT,8
    je .idx8
    cmp L_CURBIT,4
    je .idx4
    ; 1 bit
    mov rax,[rbp-40]
    imul rax,L_CURROW
    mov rcx,[rbp-32]
    shr rcx,3
    add rax,rcx
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax]
    mov rcx,[rbp-32]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    jmp .idxdone
.idx4:
    mov rax,[rbp-40]
    imul rax,L_CURROW
    mov rcx,[rbp-32]
    shr rcx,1
    add rax,rcx
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax]
    test qword [rbp-32],1
    jnz .idx4lo
    shr eax,4
    jmp .idxdone
.idx4lo:
    and eax,15
    jmp .idxdone
.idx8:
    mov rax,[rbp-40]
    imul rax,L_CURROW
    add rax,[rbp-32]
    mov rcx,[rbp-48]
    movzx eax,byte [rcx+rax]
.idxdone:
    mov [rbp-64],rax              ; index
    cmp L_CURPALPTR,0
    je .greyval
    cmp rax,L_CURPALCNT
    jae .palblack
    mov rcx,L_CURPALPTR
    movzx edx,byte [rcx+rax*4]    ; R
    mov [rbp-72],rdx
    movzx edx,byte [rcx+rax*4+1]  ; V
    mov [rbp-80],rdx
    movzx edx,byte [rcx+rax*4+2]  ; B
    mov [rbp-88],rdx
    jmp .storebgr
.palblack:
    mov qword [rbp-72],0
    mov qword [rbp-80],0
    mov qword [rbp-88],0
    jmp .storebgr
.greyval:
    mov rax,[rbp-64]
    cmp L_CURBIT,4
    je .grey4
    cmp L_CURBIT,1
    je .grey1
    jmp .greyset
.grey4:
    imul rax,17
    jmp .greyset
.grey1:
    imul rax,255
.greyset:
    mov [rbp-72],rax
    mov [rbp-80],rax
    mov [rbp-88],rax
.storebgr:
    mov rax,[rbp-88]
    mov rcx,[rbp-80]
    shl rcx,8
    or rax,rcx
    mov rcx,[rbp-72]
    shl rcx,16
    or rax,rcx
    or eax,0xFF000000
    mov rcx,[rbp-56]
    mov [rcx],eax
    jmp .convnextx
.convplane:
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    mov rcx,[rbp-48]
    cmp L_CURBIT,16
    je .plane16
    cmp L_CURBIT,48
    jae .plane16
    movzx eax,byte [rcx+rax]
    jmp .planestore
.plane16:
    movzx eax,word [rcx+rax*2]
    shr eax,8
.planestore:
    mov rcx,[rbp-24]
    mov rcx,[rcx+32]              ; octet BGRA
    mov rdx,[rbp-56]
    mov [rdx+rcx],al
    jmp .convnextx
.convmask:
    mov rax,[rbp-40]
    imul rax,L_CURW
    add rax,[rbp-32]
    mov rcx,[rbp-48]
    movzx edx,byte [rcx+rax]      ; masque
    mov rcx,[rbp-56]
    movzx eax,byte [rcx+3]        ; alpha courant
    call PspMul255
    mov rcx,[rbp-56]
    mov [rcx+3],al
.convnextx:
    inc qword [rbp-32]
    jmp .convx
.convnexty:
    inc qword [rbp-40]
    jmp .convy
.descnext:
    inc qword [rbp-16]
    jmp .descloop
.passnext:
    inc qword [rbp-8]
    jmp .passloop
.opacity:
    cmp L_CUROPACITY,255
    jae .ok
    mov qword [rbp-40],0
.opy:
    mov rax,[rbp-40]
    cmp rax,L_CURH
    jae .ok
    mov qword [rbp-32],0
.opx:
    mov rax,[rbp-32]
    cmp rax,L_CURW
    jae .opnexty
    call .destptr
    test rax,rax
    jz .opnextx
    mov [rbp-56],rax
    movzx eax,byte [rax+3]
    mov rdx,L_CUROPACITY
    call PspMul255
    mov rcx,[rbp-56]
    mov [rcx+3],al
.opnextx:
    inc qword [rbp-32]
    jmp .opx
.opnexty:
    inc qword [rbp-40]
    jmp .opy
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret
; .destptr : x=[rbp-32], y=[rbp-40] -> rax dest BGRA ou 0 hors canevas.
; Preserve tout sauf rax,rcx,rdx.
.destptr:
    mov rax,L_CURLEFT
    add rax,[rbp-32]
    test rax,rax
    js .destout
    cmp rax,L_W
    jae .destout
    mov rcx,L_CURTOP
    add rcx,[rbp-40]
    test rcx,rcx
    js .destout
    cmp rcx,L_H
    jae .destout
    imul rcx,L_W
    add rcx,rax
    mov rax,L_INFO
    mov rax,[rax+INF_OUTPTR]
    lea rax,[rax+rcx*4]
    ret
.destout:
    xor eax,eax
    ret

; --------------------------------------------------------------- compression
; PspRleExpand(rcx=src, rdx=len, r8=dst, r9=attendu, L_TMP0=mode) -> eax 1/0
; Modes : 1 = reel PSP prouve (compte exact, essaye en premier),
;  0 bit haut=repetition compte+1, bit bas=litteral compte+1,
;  2 PackBits (replis synthetiques v41). Succes seulement a sortie
;  pleine et source consommee (bourrage zero final tolere), ce qui
;  rend l'essai des modes sur.
PspRleExpand:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx               ; src
    mov [rbp-16],rdx              ; len
    mov [rbp-24],r8               ; dst
    mov [rbp-32],r9               ; attendu
    mov rax,L_TMP0
    mov [rbp-40],rax              ; mode
    mov qword [rbp-48],0          ; pos src
    mov qword [rbp-56],0          ; pos dst
.loop:
    mov rax,[rbp-56]
    cmp rax,[rbp-32]
    jae .full
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]      ; controle
    inc qword [rbp-48]
    mov [rbp-64],rax
    cmp qword [rbp-40],2
    je .packbits
    test eax,0x80
    jnz .run
    ; litteral modes 0/1
    cmp qword [rbp-40],0
    je .litplus
    mov [rbp-72],rax              ; compte exact
    test eax,eax
    jz .fail
    jmp .litcopy
.litplus:
    inc rax
    mov [rbp-72],rax
    jmp .litcopy
.run:
    and eax,0x7F
    cmp qword [rbp-40],0
    je .runplus
    mov [rbp-72],rax
    test eax,eax
    jz .fail
    jmp .runbyte
.runplus:
    inc rax
    mov [rbp-72],rax
.runbyte:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    mov [rbp-80],rax              ; valeur
    inc qword [rbp-48]
    jmp .runfill
.packbits:
    cmp eax,128
    je .loop                      ; nop
    ja .pbrun
    inc rax
    mov [rbp-72],rax
    jmp .litcopy
.pbrun:
    mov rcx,257
    sub rcx,rax
    mov [rbp-72],rcx
    jmp .runbyte
.litcopy:
    mov rax,[rbp-72]
    add rax,[rbp-56]
    cmp rax,[rbp-32]
    ja .fail
    mov rax,[rbp-72]
    add rax,[rbp-48]
    cmp rax,[rbp-16]
    ja .fail
    push rsi
    push rdi
    mov rsi,[rbp-8]
    add rsi,[rbp-48]
    mov rdi,[rbp-24]
    add rdi,[rbp-56]
    mov rcx,[rbp-72]
    rep movsb
    pop rdi
    pop rsi
    mov rax,[rbp-72]
    add [rbp-48],rax
    add [rbp-56],rax
    jmp .loop
.runfill:
    mov rax,[rbp-72]
    add rax,[rbp-56]
    cmp rax,[rbp-32]
    ja .fail
    push rdi
    mov rdi,[rbp-24]
    add rdi,[rbp-56]
    mov rax,[rbp-80]
    mov rcx,[rbp-72]
    rep stosb
    pop rdi
    mov rax,[rbp-72]
    add [rbp-56],rax
    jmp .loop
.full:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .ok
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],0
    je .fullskip
    cmp qword [rbp-40],2
    jne .fail
    cmp byte [rcx+rax],128        ; nop PackBits final tolere
    jne .fail
.fullskip:
    inc qword [rbp-48]
    jmp .full
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; Etat inflate dans le cadre PspInflateZlib (r13 = son rbp) :
; [r13-8] src, [r13-16] len, [r13-24] dst, [r13-32] dstLen,
; [r13-144] pos, [r13-152] bitBuf, [r13-160] bitCnt, [r13-168] dstPos,
; [r13-176] symboles. Tables Huffman work+0 (lit), work+1024 (dist),
; work+3072 (code-lengths) : comptes dword[16], symboles word[288] a +64.
; Longueurs work+2048 (320 o + 19 o cl).

; PspInflateBits(rcx=n) -> rax valeur ou -1. n=0 -> 0.
PspInflateBits:
    test rcx,rcx
    jz .zero
    mov r8,rcx                    ; n
.fill:
    cmp [r13-160],r8
    jae .take
    mov rax,[r13-144]
    cmp rax,[r13-16]
    jae .eof
    mov rdx,[r13-8]
    movzx edx,byte [rdx+rax]
    mov rcx,[r13-160]
    shl rdx,cl
    or [r13-152],rdx
    add qword [r13-160],8
    inc qword [r13-144]
    jmp .fill
.take:
    mov rax,[r13-152]
    mov rcx,r8
    mov rdx,1
    shl rdx,cl
    dec rdx
    and rax,rdx
    mov rdx,[r13-152]
    mov rcx,r8
    shr rdx,cl
    mov [r13-152],rdx
    sub [r13-160],r8
    ret
.zero:
    xor eax,eax
    ret
.eof:
    mov rax,-1
    ret

; PspHuffBuild(rcx=longueurs, rdx=n, r8=table) -> eax 1/0.
; Valide Kraft ; incomplet tolere seulement pour 0 ou 1 code (DEFLATE).
PspHuffBuild:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx               ; longueurs
    mov [rbp-16],rdx              ; n
    mov [rbp-24],r8               ; table
    mov rax,r8
    xor ecx,ecx
.zcounts:
    mov dword [rax+rcx*4],0
    inc rcx
    cmp rcx,16
    jb .zcounts
    mov qword [rbp-32],0          ; total codes
    mov qword [rbp-40],0          ; i
.count:
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .kraft
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,15
    ja .fail
    test eax,eax
    jz .countnext
    mov rcx,[rbp-24]
    inc dword [rcx+rax*4]
    inc qword [rbp-32]
.countnext:
    inc qword [rbp-40]
    jmp .count
.kraft:
    mov qword [rbp-48],1         ; left
    mov qword [rbp-40],1          ; len
.kloop:
    cmp qword [rbp-40],15
    ja .kdone
    shl qword [rbp-48],1
    mov rax,[rbp-24]
    mov rcx,[rbp-40]
    mov eax,[rax+rcx*4]
    sub [rbp-48],rax
    cmp qword [rbp-48],0
    jl .fail                      ; sur-souscrit
    inc qword [rbp-40]
    jmp .kloop
.kdone:
    cmp qword [rbp-48],0
    je .symbols
    cmp qword [rbp-32],1
    jbe .symbols                  ; 0 ou 1 code : incomplet tolere
    jmp .fail
.symbols:
    ; offsets par longueur a [rbp-256+len*8]
    mov qword [rbp-56],0          ; offset cumule
    mov qword [rbp-40],1
.offloop:
    cmp qword [rbp-40],15
    ja .fill
    mov rax,[rbp-56]
    mov rcx,[rbp-40]
    lea rdx,[rbp-256]
    mov [rdx+rcx*8],rax
    mov rax,[rbp-24]
    mov eax,[rax+rcx*4]
    add [rbp-56],rax
    inc qword [rbp-40]
    jmp .offloop
.fill:
    mov qword [rbp-40],0          ; i symbole
.fillloop:
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .ok
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .fillnext
    lea rdx,[rbp-256]
    mov rcx,[rdx+rax*8]
    inc qword [rdx+rax*8]
    mov rdx,[rbp-24]
    mov rax,[rbp-40]
    mov [rdx+rcx*2+64],ax
.fillnext:
    inc qword [rbp-40]
    jmp .fillloop
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; PspInflateHuff(rcx=table) -> rax symbole ou -1 (algorithme puff,
; bitBuf/bitCnt/pos en registres pendant le decodage du symbole).
PspInflateHuff:
    mov r8,[r13-152]              ; bitBuf
    mov r9,[r13-160]              ; bitCnt
    mov r10,[r13-144]             ; pos
    xor edx,edx                   ; code
    xor r11d,r11d                 ; first
    push rbx
    push rsi
    xor ebx,ebx                   ; index
    mov esi,1                     ; len
.loop:
    cmp esi,15
    ja .fail
    test r9,r9
    jnz .havebit
    cmp r10,[r13-16]
    jae .fail
    mov rax,[r13-8]
    movzx eax,byte [rax+r10]
    inc r10
    mov r8,rax
    mov r9,8
.havebit:
    mov rax,r8
    and eax,1
    shr r8,1
    dec r9
    shl edx,1
    or edx,eax                    ; code
    mov eax,[rcx+rsi*4]           ; count[len]
    mov r11d,r11d
    ; si code-first < count : trouve
    push rcx
    mov ecx,edx
    sub ecx,r11d
    cmp ecx,eax
    pop rcx
    jb .found
    add ebx,eax                   ; index += count
    add r11d,eax
    shl r11d,1                    ; first = (first+count)<<1
    inc esi
    jmp .loop
.found:
    mov eax,ebx
    add eax,edx
    sub eax,r11d
    movzx eax,word [rcx+rax*2+64]
    mov [r13-152],r8
    mov [r13-160],r9
    mov [r13-144],r10
    pop rsi
    pop rbx
    ret
.fail:
    mov [r13-152],r8
    mov [r13-160],r9
    mov [r13-144],r10
    pop rsi
    pop rbx
    mov rax,-1
    ret

; PspInflateZlib(rcx=src, rdx=len, r8=dst, r9=attendu) -> eax 1/0.
; LZ77 PSP = zlib (en-tete + DEFLATE + Adler-32 verifie) ; repli DEFLATE
; brut si l'en-tete zlib est invalide. Sortie exacte exigee.
; Strict RFC1950 member, may be followed by unrelated records. Return rdx
; consumed bytes including header and Adler. Same explicit info fifth arg.
PspInflateStrictZlibMember:
    mov r10d,2
    jmp PspInflateZlib.common
PspInflateStrictRawCapped:
    mov r10d,3
    jmp PspInflateZlib.common
PspInflateStrictRaw:
    mov r10d,1
    jmp PspInflateZlib.common
PspInflateZlib:
    xor r10d,r10d
.common:
    push rbp
    mov rbp,rsp
    sub rsp,224
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-184],r13            ; sauvegarde (r13 = cadre inflate)
    mov r13,rbp
    test r10d,r10d
    jz .legacyinfo
    mov rax,[rbp+48]
    jmp .haveinfo
.legacyinfo:
    mov rax,L_INFO
.haveinfo:
    mov [rbp-192],rax ; info for raw and legacy callers
    mov qword [rbp-40],0          ; zlib ?
    mov qword [rbp-144],0         ; pos
    mov qword [rbp-152],0         ; bitBuf
    mov qword [rbp-160],0         ; bitCnt
    mov qword [rbp-168],0         ; dstPos
    mov qword [rbp-176],0         ; symboles
    mov [rbp-200],r10d ; explicit mode
    mov qword [rbp-208],0 ; block count
    test r10d,1
    jz .zlibdetect
    mov qword [rbp-40],2 ; strict raw, no zlib autodetect
    jmp .blocks
.zlibdetect:
    cmp qword [rbp-16],2
    jb .invalidheader
    mov rax,[rbp-8]
    movzx eax,byte [rax]
    mov [rbp-120],rax             ; CMF
    mov rax,[rbp-8]
    movzx eax,byte [rax+1]
    mov [rbp-128],rax             ; FLG
    mov rax,[rbp-120]
    and eax,15
    cmp eax,8
    jne .invalidheader
    mov rax,[rbp-120]
    shr eax,4
    cmp eax,7
    ja .invalidheader
    test qword [rbp-128],0x20     ; dictionnaire predefini : pas zlib ici
    jnz .invalidheader
    mov rax,[rbp-120]
    shl eax,8
    or rax,[rbp-128]
    xor edx,edx
    mov ecx,31
    div rcx
    test edx,edx
    jnz .invalidheader
    mov qword [rbp-40],1
    mov qword [rbp-144],2
    jmp .blocks
.invalidheader:
    cmp dword [rbp-200],2
    je .fail
.blocks:
    cmp dword [rbp-200],2
    jb .blockread
    inc qword [rbp-208]
    cmp qword [rbp-208],8192
    ja .fail
    mov rcx,[rbp-192]
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz .fail
.blockread:
    mov ecx,1
    call PspInflateBits
    cmp rax,-1
    je .fail
    mov [rbp-48],rax              ; final
    mov ecx,2
    call PspInflateBits
    cmp rax,-1
    je .fail
    mov [rbp-56],rax              ; type
    cmp eax,0
    je .stored
    cmp eax,1
    je .fixed
    cmp eax,2
    je .dynamic
    jmp .fail
.stored:
    mov qword [rbp-152],0         ; alignement octet
    mov qword [rbp-160],0
    mov rcx,[rbp-144]
    add rcx,4
    cmp rcx,[rbp-16]
    ja .fail
    mov rdx,[rbp-8]
    add rdx,[rbp-144]
    movzx eax,word [rdx]
    mov [rbp-104],rax             ; LEN
    movzx eax,word [rdx+2]
    xor eax,0xFFFF
    cmp rax,[rbp-104]
    jne .fail
    add qword [rbp-144],4
    mov rcx,[rbp-144]
    add rcx,[rbp-104]
    cmp rcx,[rbp-16]
    ja .fail
    mov rcx,[rbp-168]
    add rcx,[rbp-104]
    cmp rcx,[rbp-32]
    ja .fail
    push rsi
    push rdi
    mov rsi,[rbp-8]
    add rsi,[rbp-144]
    mov rdi,[rbp-24]
    add rdi,[rbp-168]
    mov rcx,[rbp-104]
    rep movsb
    pop rdi
    pop rsi
    mov rcx,[rbp-104]
    add [rbp-144],rcx
    add [rbp-168],rcx
    jmp .blockdone
.fixed:
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    add rax,2048
    mov [rbp-136],rax             ; longueurs
    mov qword [rbp-88],0
.fixedloop:
    cmp qword [rbp-88],288
    jae .fixeddist
    mov rax,[rbp-88]
    cmp rax,144
    jb .flen8
    cmp rax,256
    jb .flen9
    cmp rax,280
    jb .flen7
    mov edx,8
    jmp .flenset
.flen8:
    mov edx,8
    jmp .flenset
.flen9:
    mov edx,9
    jmp .flenset
.flen7:
    mov edx,7
.flenset:
    mov rax,[rbp-136]
    mov rcx,[rbp-88]
    mov [rax+rcx],dl
    inc qword [rbp-88]
    jmp .fixedloop
.fixeddist:
    mov qword [rbp-88],0
.fdloop:
    cmp qword [rbp-88],32
    jae .buildtables
    mov rax,[rbp-136]
    mov rcx,[rbp-88]
    mov byte [rax+rcx+288],5
    inc qword [rbp-88]
    jmp .fdloop
.buildtables:
    mov qword [rbp-64],288
    mov qword [rbp-72],32
    jmp .build
.dynamic:
    mov ecx,5
    call PspInflateBits
    cmp rax,-1
    je .fail
    add rax,257
    mov [rbp-64],rax              ; HLIT
    cmp rax,288
    ja .fail
    mov ecx,5
    call PspInflateBits
    cmp rax,-1
    je .fail
    inc rax
    mov [rbp-72],rax              ; HDIST
    cmp rax,32
    ja .fail
    mov ecx,4
    call PspInflateBits
    cmp rax,-1
    je .fail
    add rax,4
    mov [rbp-80],rax              ; HCLEN
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    add rax,2048
    mov [rbp-136],rax
    push rdi
    mov rdi,rax
    mov ecx,512
    xor eax,eax
    rep stosb
    pop rdi
    mov qword [rbp-88],0
.clloop:
    mov rax,[rbp-88]
    cmp rax,[rbp-80]
    jae .clbuild
    mov ecx,3
    call PspInflateBits
    cmp rax,-1
    je .fail
    mov [rbp-120],rax
    lea rcx,[pspClOrder]
    mov rax,[rbp-88]
    movzx eax,byte [rcx+rax]
    mov rcx,[rbp-136]
    mov rdx,[rbp-120]
    mov [rcx+rax+320],dl
    inc qword [rbp-88]
    jmp .clloop
.clbuild:
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    mov rcx,[rbp-136]
    add rcx,320
    mov edx,19
    lea r8,[rax+3072]             ; table cl
    call PspHuffBuild
    test eax,eax
    jz .fail
    mov qword [rbp-88],0          ; i longueurs lit+dist
.dynloop:
    mov rax,[rbp-64]
    add rax,[rbp-72]
    cmp [rbp-88],rax
    jae .dyncheck
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    lea rcx,[rax+3072]
    call PspInflateHuff
    cmp rax,-1
    je .fail
    mov [rbp-96],rax              ; symbole longueur
    cmp rax,16
    jb .dynlit
    cmp rax,16
    je .dynrep16
    cmp rax,17
    je .dynrep17
    cmp rax,18
    je .dynrep18
    jmp .fail
.dynlit:
    mov rcx,[rbp-136]
    mov rdx,[rbp-88]
    mov rax,[rbp-96]
    mov [rcx+rdx],al
    inc qword [rbp-88]
    jmp .dynloop
.dynrep16:
    cmp qword [rbp-88],0
    je .fail
    mov ecx,2
    call PspInflateBits
    cmp rax,-1
    je .fail
    add rax,3
    mov [rbp-104],rax             ; repetitions
    mov rcx,[rbp-136]
    mov rdx,[rbp-88]
    movzx eax,byte [rcx+rdx-1]
    mov [rbp-120],rax             ; valeur repetee
    jmp .dynfill
.dynrep17:
    mov ecx,3
    call PspInflateBits
    cmp rax,-1
    je .fail
    add rax,3
    mov [rbp-104],rax
    mov qword [rbp-120],0
    jmp .dynfill
.dynrep18:
    mov ecx,7
    call PspInflateBits
    cmp rax,-1
    je .fail
    add rax,11
    mov [rbp-104],rax
    mov qword [rbp-120],0
.dynfill:
    mov rax,[rbp-88]
    add rax,[rbp-104]
    mov rcx,[rbp-64]
    add rcx,[rbp-72]
    cmp rax,rcx
    ja .fail
.dynfillloop:
    cmp qword [rbp-104],0
    je .dynloop
    mov rcx,[rbp-136]
    mov rdx,[rbp-88]
    mov rax,[rbp-120]
    mov [rcx+rdx],al
    inc qword [rbp-88]
    dec qword [rbp-104]
    jmp .dynfillloop
.dyncheck:
    mov rcx,[rbp-136]
    cmp byte [rcx+256],0
    je .fail                      ; fin de bloc absente
.build:
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    mov rcx,[rbp-136]
    mov rdx,[rbp-64]
    mov r8,rax
    call PspHuffBuild
    test eax,eax
    jz .fail
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    mov rcx,[rbp-136]
    add rcx,[rbp-64]
    mov rdx,[rbp-72]
    lea r8,[rax+1024]
    call PspHuffBuild
    test eax,eax
    jz .fail
.symloop:
    inc qword [rbp-176]
    mov rax,[rbp-176]
    and rax,8191
    jnz .symdecode
    mov edx,2048
    mov rcx,[rbp-192]
    call BudgetCharge
    test eax,eax
    jz .fail
.symdecode:
    mov rax,[rbp-192]
    mov rcx,[rax+INF_WORKPTR]
    call PspInflateHuff
    cmp rax,-1
    je .fail
    mov [rbp-96],rax
    cmp rax,256
    jb .literal
    je .blockdone
    cmp rax,285
    ja .fail
    sub rax,257
    mov [rbp-120],rax
    lea rcx,[pspLenBase]
    movzx eax,word [rcx+rax*2]
    mov [rbp-104],rax
    lea rcx,[pspLenExtra]
    mov rax,[rbp-120]
    movzx ecx,byte [rcx+rax]
    call PspInflateBits
    cmp rax,-1
    je .fail
    add [rbp-104],rax
    mov rax,[rbp-192]
    mov rax,[rax+INF_WORKPTR]
    lea rcx,[rax+1024]
    call PspInflateHuff
    cmp rax,-1
    je .fail
    cmp rax,29
    ja .fail
    mov [rbp-120],rax
    lea rcx,[pspDistBase]
    movzx eax,word [rcx+rax*2]
    mov [rbp-112],rax
    lea rcx,[pspDistExtra]
    mov rax,[rbp-120]
    movzx ecx,byte [rcx+rax]
    call PspInflateBits
    cmp rax,-1
    je .fail
    add [rbp-112],rax
    mov rcx,[rbp-112]
    cmp rcx,[rbp-168]
    ja .fail                      ; distance avant le debut
    mov rcx,[rbp-168]
    add rcx,[rbp-104]
    cmp rcx,[rbp-32]
    ja .fail
    mov qword [rbp-88],0
.matchloop:
    mov rax,[rbp-88]
    cmp rax,[rbp-104]
    jae .symloop
    mov rcx,[rbp-168]
    sub rcx,[rbp-112]
    mov rdx,[rbp-24]
    movzx ecx,byte [rdx+rcx]
    mov rdx,[rbp-24]
    mov r8,[rbp-168]
    mov [rdx+r8],cl
    inc qword [rbp-168]
    inc qword [rbp-88]
    jmp .matchloop
.literal:
    mov rcx,[rbp-168]
    cmp rcx,[rbp-32]
    jae .fail
    mov rdx,[rbp-24]
    mov rcx,[rbp-96]
    mov r8,[rbp-168]
    mov [rdx+r8],cl
    inc qword [rbp-168]
    jmp .symloop
.blockdone:
    cmp qword [rbp-48],0
    je .blocks
    mov rax,[rbp-168]
    cmp rax,[rbp-32]
    jne .fail                     ; sortie exacte exigee
    cmp qword [rbp-40],2
    jne .notstrictraw
    mov rax,[rbp-144]
    cmp rax,[rbp-16]
    jne .fail ; exact consumed bytes; no appended members
    jmp .ok
.notstrictraw:
    cmp qword [rbp-40],0
    je .ok                        ; DEFLATE brut : pas d'Adler
    mov rcx,[rbp-144]
    add rcx,4
    cmp rcx,[rbp-16]
    ja .fail
    mov rdx,[rbp-8]
    add rdx,[rbp-144]
    movzx eax,byte [rdx]
    shl eax,8
    movzx ecx,byte [rdx+1]
    or eax,ecx
    shl eax,8
    movzx ecx,byte [rdx+2]
    or eax,ecx
    shl eax,8
    movzx ecx,byte [rdx+3]
    or eax,ecx
    mov [rbp-120],rax             ; Adler attendu
    mov qword [rbp-128],1         ; a
    mov qword [rbp-136],0         ; b (longueurs mortes)
    mov qword [rbp-88],0
.adlerloop:
    mov rax,[rbp-88]
    cmp rax,[rbp-32]
    jae .adlerdone
    mov rcx,[rbp-24]
    movzx eax,byte [rcx+rax]
    add [rbp-128],rax
    cmp qword [rbp-128],65521
    jb .adlerb
    sub qword [rbp-128],65521
.adlerb:
    mov rax,[rbp-128]
    add [rbp-136],rax
.adlerbmod:
    cmp qword [rbp-136],65521
    jb .adlernext
    sub qword [rbp-136],65521
    jmp .adlerbmod
.adlernext:
    inc qword [rbp-88]
    jmp .adlerloop
.adlerdone:
    mov rax,[rbp-136]
    shl rax,16
    or rax,[rbp-128]
    cmp rax,[rbp-120]
    jne .fail
.ok:
    mov rdx,[rbp-144]
    add rdx,4 ; strict zlib member consumed incl Adler
    mov r13,[rbp-184]
    mov eax,1
    leave
    ret
.fail:
    mov r13,[rbp-184]
    xor eax,eax
    leave
    ret
