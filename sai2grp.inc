; ============================================================================
; sai2grp.inc - decodeurs PaintTool SAI2 (vignette thum/jssf) et GRP
; (SZDD contenant un BMP), 100% assembleur maison, Haswell x86-64.
; Aucun appel Windows, aucune librairie : fonctions pures memoire -> BGRA.
; A inclure APRES decoders.inc (INF_*/BudgetInit/BudgetCharge/
; DecodeJpegNative), jpeg-perf-v42.inc, jpeg-perf-v43.inc et
; bmpfix.inc (DecodeBmpRleNative, le decodeur BMP existant).
;
; ABI commune : rcx=buf, rdx=len, r8d=thumbSize, r9=info (INF_*).
; Retour 1 ok, 0 echec, 2 outCap (detail 16|etape<<8, outW/H poses),
; 3 workCap (detail 17|etape<<8, INF_WORKNEED pose), 4 variante non
; supportee (detail 78/79|etape<<8, a mapper raison=7 par l'appelant),
; budget depasse : retour 0, detail 33|etape<<8.
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (Win64).
;
; ---- DecodeSai2Native : detail 78, INF_FMT='2'
; Format (specification non officielle photopea/SAI2-specification et
; libsai de Wunkolo, MIT, pour la conversion jssf->JPEG ; reimplemen-
; tation assembleur originale) :
; - en-tete 64 o : "SAI-CANVAS-TYPE0", flags u32, canvasW u32,
;   canvasH u32, inconnu, N chunks u32, inconnu, 16 o zeros,
;   0xFF808080, asci4 (blend "norm") ;
; - liste de N chunks de 16 o a l'offset 64 : asci4 type, u32 id,
;   u32 offset, u32 zero ("hist","thum","intg","layr","lpix",...) ;
;   la fin d'un chunk = plus petit offset de chunk strictement
;   superieur, sinon la fin du fichier ;
; - chunk "thum" : u32 thumbW, u32 thumbH, asci4 format. Seul
;   "jssf" est decode ; "dpcm" (vignette lossless ou composite
;   "intg" en tuiles dpcm) = retour 4, etape 3. Le composite plein
;   format des calques n'est pas implemente : la vignette embarquee
;   est rendue (srcW/srcH = canvas, outW/outH = vignette eventuelle-
;   ment reduite par le denominateur DCT du decodeur JPEG selon
;   thumbSize, INF_SCALE = ce denominateur) ;
; - "jssf" : u16 largeur, u16 hauteur, u16 canaux (1 gris ou 3
;   YCbCr 4:4:4, sinon retour 4 etape 4), tables de quantification
;   JPEG 64 o (1 si gris, 2 si couleur, ordre zigzag tel que stocke,
;   aucun octet nul), puis ceil(hauteur/8) rangees de MCU, chacune
;   prefixee par sa longueur u16 LE suivie du flux entropique JPEG
;   (Huffman standard Annexe K, echappements FF00 inclus) ; apres la
;   derniere rangee, au plus 16 octets de bourrage nuls sont toleres
;   (1 octet dans le fichier de Jerome). Conversion en JPEG standard
;   dans le work : SOI, DQT (tables du fichier), SOF0 4:4:4, DHT
;   standard, DRI = ceil(largeur/8) MCU (une rangee), SOS, rangees
;   separees par RSTn cycliques, EOI ; puis DecodeJpegNative existant.
; - work : [0, jpegWorkEst) reserve au decodeur JPEG (JPG_PLANES +
;   canaux * plans au denominateur choisi, comme JpegSofAlloc),
;   JPEG assemble ensuite ; INF_WORKSIZE est reduit a jpegWorkEst
;   pendant l'appel et restaure apres, dans tous les cas.
; - bornes : canvas 1..262144 par cote, N 1..4096 et liste entiere
;   dans le fichier, thum apres la liste, vignette 1..16384 par cote
;   et <= 64 Mpx, dimensions jssf == dimensions thum, toute lecture
;   bornee par la fin du chunk thum. Budget : chunk/4 + 4096 unites
;   plus le budget propre du decodeur JPEG.
; - INF_DIAG0 = taille du chunk thum (ou detail JPEG si echec
;   etape 6), INF_DIAG1 = canaux.
; Etapes detail 78 : 1 signature/en-tete/canvas, 2 liste de chunks /
; thum absent, 3 en-tete thum / format non jssf (dpcm = retour 4),
; 4 en-tete jssf / canaux (retour 4 si != 1/3) / quant / rangees MCU,
; 5 capacites sortie/work, 6 decodeur JPEG.
;
; ---- DecodeGrpNative : detail 79, INF_FMT='Z'
; Format GRP = conteneur SZDD (compression Microsoft "expand") :
; - en-tete 14 o : "SZDD", 88 F0 27 33, octet quelconque (caractere
;   manquant historique), 00, taille decompressee u32 LE ;
; - flux LZSS : anneau 4096 octets initialise a des espaces (0x20),
;   curseur d'ecriture initial 4096-16 = 4080 (et non 4078 comme le
;   LZSS Okumura des .iaf), octets de drapeaux consommes LSB d'abord,
;   bit 1 = litteral, bit 0 = match sur 2 octets (pos = b0 |
;   ((b1 & 0xF0) << 4), longueur = (b1 & 0x0F) + 3), chaque octet
;   emis est ecrit dans l'anneau au curseur (copie octet par octet,
;   recouvrements compris) ;
; - le contenu decompresse doit etre un BMP ("BM"), decode par
;   DecodeBmpRleNative existant (detail 39 remappe en 79|5<<8,
;   detail JPEG/BMP d'origine dans INF_DIAG0 en cas d'echec) ;
;   contenu non-BMP = retour 4, etape 4.
; - work : anneau 4096 o @0, reserve palette BMP @4096 (8192 o en
;   tout), BMP decompresse @8192 ; INF_WORKSIZE reduit a 8192
;   pendant l'appel BMP et restaure apres.
; - bornes : taille decompressee 18..256 Mio, flux tronque avant
;   la taille declaree = echec etape 3, octets apres la fin de la
;   sortie ignores. Budget : (decompresse + len)/4 + 4096 unites
;   plus le budget propre du decodeur BMP.
; - srcW/srcH = outW/outH = dimensions du BMP interne, INF_SCALE=1,
;   INF_DIAG0 = taille decompressee, INF_DIAG1 = taille du fichier.
; Etapes detail 79 : 1 signature/en-tete/taille, 2 capacite work,
; 3 flux LZSS tronque, 4 contenu non-BMP (retour 4), 5 decodeur BMP.
; ============================================================================

%ifndef JPG_PLANES
%define JPG_PLANES 81920
%endif

; ---------------------------------------------------------------- SAI2
; Locaux : -8 buf -16 len -24 thumb -32 info -40 etape -48 canvasW
; -56 canvasH -64 nChunks -72 thumOff -80 thumEnd -88 thumbW
; -96 thumbH -104 canaux -112 rangees -120 scanSum -128 jpegWorkEst
; -136 jpegAlloc -144 workNeed -152 denom -160 outW -168 outH
; -176 jpegPtr -184 jpegLen -192 pos -200 tmp -208 i -216 tmp2
; -224 workSizeSauve -232 rc -240 quantOff -248 rowsOff
; Registres sauves a [rbp-520..-568], shadow Win64 en bas de cadre.
DecodeSai2Native:
    push rbp
    mov rbp,rsp
    sub rsp,576
    mov [rbp-520],rbx
    mov [rbp-528],rdi
    mov [rbp-536],rsi
    mov [rbp-544],r12
    mov [rbp-552],r13
    mov [rbp-560],r14
    mov [rbp-568],r15
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov eax,r8d
    mov [rbp-24],rax
    mov [rbp-32],r9
    mov qword [rbp-40],1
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
    mov dword [rax+INF_DETAIL],78+(1<<8)
    mov qword [rax+INF_DIAG0],0
    mov qword [rax+INF_DIAG1],0
    cmp qword [rbp-8],0
    je .fail
    cmp qword [rbp-16],64
    jb .fail
    mov rax,[rbp-8]
    cmp dword [rax],'SAI-'
    jne .fail
    cmp dword [rax+4],'CANV'
    jne .fail
    cmp dword [rax+8],'AS-T'
    jne .fail
    cmp dword [rax+12],'YPE0'
    jne .fail
    mov eax,[rax+20]
    mov [rbp-48],rax            ; canvasW
    mov rax,[rbp-8]
    mov eax,[rax+24]
    mov [rbp-56],rax            ; canvasH
    cmp qword [rbp-48],1
    jb .fail
    cmp qword [rbp-48],262144
    ja .fail
    cmp qword [rbp-56],1
    jb .fail
    cmp qword [rbp-56],262144
    ja .fail
    mov rax,[rbp-32]
    mov edx,[rbp-48]
    mov [rax+INF_SRCW],edx
    mov edx,[rbp-56]
    mov [rax+INF_SRCH],edx
    mov qword [rbp-40],2
    mov rax,[rbp-8]
    mov eax,[rax+32]
    mov [rbp-64],rax            ; N chunks
    cmp qword [rbp-64],1
    jb .fail
    cmp qword [rbp-64],4096
    ja .fail
    mov rax,[rbp-64]
    shl rax,4
    add rax,64
    cmp rax,[rbp-16]
    ja .fail                    ; liste de chunks hors fichier
    mov [rbp-200],rax           ; fin de la liste
    ; chercher "thum" (premiere occurrence) et la fin du chunk
    mov qword [rbp-72],0
    xor r12,r12                 ; i
.findthum:
    cmp r12,[rbp-64]
    jae .finddone
    mov rax,r12
    shl rax,4
    add rax,64
    add rax,[rbp-8]
    cmp dword [rax],'thum'
    jne .findnext
    cmp qword [rbp-72],0
    jne .findnext
    cmp dword [rax+12],0
    jne .fail                   ; offset thum > 4 Gio non supporte
    mov eax,[rax+8]
    mov [rbp-72],rax            ; thumOff
.findnext:
    inc r12
    jmp .findthum
.finddone:
    cmp qword [rbp-72],0
    je .unsupported             ; pas de vignette : retour 4 etape 2
    mov rax,[rbp-72]
    cmp rax,[rbp-200]
    jb .fail                    ; thum dans l'en-tete/la liste
    cmp rax,[rbp-16]
    jae .fail
    mov rax,[rbp-16]
    mov [rbp-80],rax            ; thumEnd = len par defaut
    xor r12,r12
.endloop:
    cmp r12,[rbp-64]
    jae .enddone
    mov rax,r12
    shl rax,4
    add rax,64
    add rax,[rbp-8]
    mov eax,[rax+8]             ; offset chunk i
    cmp rax,[rbp-72]
    jbe .endnext
    cmp rax,[rbp-80]
    jae .endnext
    mov [rbp-80],rax
.endnext:
    inc r12
    jmp .endloop
.enddone:
    mov rax,[rbp-80]
    sub rax,[rbp-72]
    mov rcx,[rbp-32]
    mov [rcx+INF_DIAG0],rax     ; taille chunk thum
    cmp rax,12
    jb .fail
    mov qword [rbp-40],3
    mov rax,[rbp-8]
    add rax,[rbp-72]
    mov eax,[rax]
    mov [rbp-88],rax            ; thumbW
    mov rax,[rbp-8]
    add rax,[rbp-72]
    mov eax,[rax+4]
    mov [rbp-96],rax            ; thumbH
    cmp qword [rbp-88],1
    jb .fail
    cmp qword [rbp-88],16384
    ja .fail
    cmp qword [rbp-96],1
    jb .fail
    cmp qword [rbp-96],16384
    ja .fail
    mov rax,[rbp-88]
    imul rax,[rbp-96]
    cmp rax,67108864
    ja .fail
    mov rax,[rbp-8]
    add rax,[rbp-72]
    cmp dword [rax+8],'jssf'
    je .jssf
    cmp dword [rax+8],'dpcm'
    je .unsupported             ; vignette dpcm : retour 4 etape 3
    jmp .fail
.jssf:
    mov qword [rbp-40],4
    mov rax,[rbp-80]
    sub rax,[rbp-72]
    cmp rax,18                  ; 12 thum + 4 tag + 6 en-tete jssf
    jb .fail
    mov rax,[rbp-8]
    add rax,[rbp-72]
    movzx eax,word [rax+12]
    cmp rax,[rbp-88]
    jne .fail                   ; largeur jssf != thum
    mov rax,[rbp-8]
    add rax,[rbp-72]
    movzx eax,word [rax+14]
    cmp rax,[rbp-96]
    jne .fail
    mov rax,[rbp-8]
    add rax,[rbp-72]
    movzx eax,word [rax+16]
    mov [rbp-104],rax           ; canaux
    mov rcx,[rbp-32]
    mov [rcx+INF_DIAG1],rax
    cmp qword [rbp-104],1
    je .chanok
    cmp qword [rbp-104],3
    je .chanok
    jmp .unsupported            ; canaux != 1/3 : retour 4 etape 4
.chanok:
    mov rax,[rbp-72]
    add rax,18
    mov [rbp-240],rax           ; quantOff
    mov rax,[rbp-104]
    cmp rax,1
    je .nq1
    mov rax,128
    jmp .nqdone
.nq1:
    mov rax,64
.nqdone:
    add rax,[rbp-240]
    mov [rbp-248],rax           ; rowsOff
    cmp rax,[rbp-80]
    ja .fail
    ; aucun octet de quantification nul
    mov rsi,[rbp-8]
    add rsi,[rbp-240]
    mov rcx,[rbp-248]
    sub rcx,[rbp-240]
.qloop:
    test rcx,rcx
    jz .qdone
    cmp byte [rsi],0
    je .fail
    inc rsi
    dec rcx
    jmp .qloop
.qdone:
    ; rangees MCU : ceil(thumbH/8), longueurs u16 LE
    mov rax,[rbp-96]
    add rax,7
    shr rax,3
    mov [rbp-112],rax
    mov qword [rbp-120],0       ; scanSum
    mov rax,[rbp-248]
    mov [rbp-192],rax           ; pos
    xor r12,r12
.rowloop:
    cmp r12,[rbp-112]
    jae .rowdone
    mov rax,[rbp-192]
    add rax,2
    cmp rax,[rbp-80]
    ja .fail
    mov rax,[rbp-8]
    add rax,[rbp-192]
    movzx eax,word [rax]        ; longueur rangee
    test eax,eax
    jz .fail
    add [rbp-120],rax
    add rax,2
    add [rbp-192],rax
    mov rax,[rbp-192]
    cmp rax,[rbp-80]
    ja .fail
    inc r12
    jmp .rowloop
.rowdone:
    mov rax,[rbp-80]
    sub rax,[rbp-192]           ; bourrage final
    cmp rax,16
    ja .fail
    mov rsi,[rbp-8]
    add rsi,[rbp-192]
.padloop:
    test rax,rax
    jz .paddone
    cmp byte [rsi],0
    jne .fail
    inc rsi
    dec rax
    jmp .padloop
.paddone:
    ; budget : chunk/4 + 4096 (le decodeur JPEG charge le sien)
    mov rax,[rbp-40]
    shl rax,8
    or rax,78
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    mov rdx,[rbp-80]
    sub rdx,[rbp-72]
    shr rdx,2
    add rdx,4096
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    ; denominateur DCT comme JpegSofAlloc
    mov qword [rbp-40],5
    mov rax,[rbp-88]
    cmp rax,[rbp-96]
    jae .longok
    mov rax,[rbp-96]
.longok:
    mov [rbp-200],rax           ; cote long
    mov qword [rbp-152],1
    mov rax,[rbp-200]
    shr rax,1
    cmp rax,[rbp-24]
    jb .denomdone
    mov qword [rbp-152],2
    mov rax,[rbp-200]
    shr rax,2
    cmp rax,[rbp-24]
    jb .denomdone
    mov qword [rbp-152],4
    mov rax,[rbp-200]
    shr rax,3
    cmp rax,[rbp-24]
    jb .denomdone
    mov qword [rbp-152],8
.denomdone:
    mov rax,[rbp-88]
    add rax,[rbp-152]
    dec rax
    xor edx,edx
    div qword [rbp-152]
    mov [rbp-160],rax           ; outW
    mov rax,[rbp-96]
    add rax,[rbp-152]
    dec rax
    xor edx,edx
    div qword [rbp-152]
    mov [rbp-168],rax           ; outH
    mov rcx,[rbp-32]
    mov eax,[rbp-160]
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp-168]
    mov [rcx+INF_OUTH],eax
    mov eax,[rbp-152]
    mov [rcx+INF_SCALE],eax
    cmp qword [rcx+INF_OUTPTR],0
    je .outcap
    mov rax,[rbp-160]
    imul rax,[rbp-168]
    shl rax,2
    cmp rax,[rcx+INF_OUTCAP]
    ja .outcap
    ; jpegWorkEst = JPG_PLANES + canaux * planW * planH
    mov rax,8
    xor edx,edx
    div qword [rbp-152]         ; n = 8/denom
    mov [rbp-200],rax
    mov rax,[rbp-88]
    add rax,7
    shr rax,3
    imul rax,[rbp-200]          ; planW
    mov [rbp-216],rax
    mov rax,[rbp-96]
    add rax,7
    shr rax,3
    imul rax,[rbp-200]          ; planH
    imul rax,[rbp-216]
    imul rax,[rbp-104]
    add rax,JPG_PLANES
    add rax,63
    and rax,-64
    mov [rbp-128],rax           ; jpegWorkEst
    mov rax,[rbp-120]
    mov rcx,[rbp-112]
    lea rax,[rax+rcx*2+1024]    ; jpegAlloc (en-tetes + RST + marge)
    mov [rbp-136],rax
    add rax,[rbp-128]
    add rax,63
    and rax,-64
    mov [rbp-144],rax           ; workNeed
    mov rcx,[rbp-32]
    mov [rcx+INF_WORKNEED],rax
    cmp qword [rcx+INF_WORKPTR],0
    je .workcap
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workcap
    mov rax,[rcx+INF_WORKPTR]
    add rax,[rbp-128]
    mov [rbp-176],rax           ; jpegPtr
    ; ---- assemblage JPEG dans work+jpegWorkEst (rdi = curseur)
    mov rdi,[rbp-176]
    mov word [rdi],0xD8FF       ; SOI
    add rdi,2
    xor r12,r12                 ; q
.dqtloop:
    cmp qword [rbp-104],1
    je .dqt1
    cmp r12,2
    jae .dqtdone
    jmp .dqtgo
.dqt1:
    cmp r12,1
    jae .dqtdone
.dqtgo:
    mov byte [rdi],0xFF
    mov byte [rdi+1],0xDB
    mov byte [rdi+2],0
    mov byte [rdi+3],67         ; longueur 64+3
    mov [rdi+4],r12b
    add rdi,5
    mov rsi,[rbp-8]
    add rsi,[rbp-240]
    mov rax,r12
    shl rax,6
    add rsi,rax
    mov ecx,64
    rep movsb
    inc r12
    jmp .dqtloop
.dqtdone:
    ; SOF0
    mov byte [rdi],0xFF
    mov byte [rdi+1],0xC0
    mov byte [rdi+2],0
    mov rax,[rbp-104]
    lea rax,[rax*2+rax+8]       ; longueur 8+3*canaux
    mov [rdi+3],al
    mov byte [rdi+4],8          ; precision
    mov rax,[rbp-96]
    shr rax,8
    mov [rdi+5],al
    mov rax,[rbp-96]
    mov [rdi+6],al
    mov rax,[rbp-88]
    shr rax,8
    mov [rdi+7],al
    mov rax,[rbp-88]
    mov [rdi+8],al
    mov rax,[rbp-104]
    mov [rdi+9],al
    add rdi,10
    mov r12,1                   ; id composant
.sofloop:
    cmp r12,[rbp-104]
    ja .sofdone
    mov [rdi],r12b
    mov byte [rdi+1],0x11       ; 4:4:4
    cmp r12,1
    je .sofq0
    mov byte [rdi+2],1
    jmp .sofnext
.sofq0:
    mov byte [rdi+2],0
.sofnext:
    add rdi,3
    inc r12
    jmp .sofloop
.sofdone:
    ; DHT standard (216 o gris : DC0+AC0, 432 o couleur)
    lea rsi,[Sai2GrpDht]
    mov ecx,216
    cmp qword [rbp-104],1
    je .dhtcopy
    mov ecx,432
.dhtcopy:
    rep movsb
    ; DRI = ceil(thumbW/8) MCU par rangee
    mov byte [rdi],0xFF
    mov byte [rdi+1],0xDD
    mov byte [rdi+2],0
    mov byte [rdi+3],4
    mov rax,[rbp-88]
    add rax,7
    shr rax,3
    mov [rbp-200],rax
    shr rax,8
    mov [rdi+4],al
    mov rax,[rbp-200]
    mov [rdi+5],al
    add rdi,6
    ; SOS
    mov byte [rdi],0xFF
    mov byte [rdi+1],0xDA
    mov byte [rdi+2],0
    mov rax,[rbp-104]
    lea rax,[rax*2+6]           ; longueur 6+2*canaux
    mov [rdi+3],al
    mov rax,[rbp-104]
    mov [rdi+4],al
    add rdi,5
    mov r12,1
.sosloop:
    cmp r12,[rbp-104]
    ja .sosdone
    mov [rdi],r12b
    cmp r12,1
    je .sost0
    mov byte [rdi+1],0x11       ; DC1/AC1
    jmp .sosnext
.sost0:
    mov byte [rdi+1],0          ; DC0/AC0
.sosnext:
    add rdi,2
    inc r12
    jmp .sosloop
.sosdone:
    mov byte [rdi],0            ; Ss
    mov byte [rdi+1],63         ; Se
    mov byte [rdi+2],0          ; Ah/Al
    add rdi,3
    ; rangees MCU separees par RSTn
    mov rax,[rbp-248]
    mov [rbp-192],rax           ; pos source
    xor r12,r12                 ; i rangee
.scanloop:
    cmp r12,[rbp-112]
    jae .scandone
    test r12,r12
    jz .norst
    mov byte [rdi],0xFF
    mov rax,r12
    dec rax
    and eax,7
    add eax,0xD0
    mov [rdi+1],al
    add rdi,2
.norst:
    mov rax,[rbp-8]
    add rax,[rbp-192]
    movzx ecx,word [rax]        ; longueur rangee (validee)
    lea rsi,[rax+2]
    mov rax,rcx
    add rax,2
    add [rbp-192],rax
    rep movsb
    inc r12
    jmp .scanloop
.scandone:
    mov word [rdi],0xD9FF       ; EOI
    add rdi,2
    mov rax,rdi
    sub rax,[rbp-176]
    mov [rbp-184],rax           ; jpegLen
    ; ---- delegation DecodeJpegNative, work reduit a jpegWorkEst
    mov qword [rbp-40],6
    mov rcx,[rbp-32]
    mov rax,[rcx+INF_WORKSIZE]
    mov [rbp-224],rax
    mov rax,[rbp-128]
    mov [rcx+INF_WORKSIZE],rax
    mov rcx,[rbp-176]
    mov rdx,[rbp-184]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DecodeJpegNative
    mov [rbp-232],rax           ; rc
    mov rcx,[rbp-32]
    mov rax,[rbp-224]
    mov [rcx+INF_WORKSIZE],rax  ; restaure dans tous les cas
    mov eax,[rcx+INF_DETAIL]
    mov [rbp-200],rax           ; detail JPEG d'origine
    ; src = canvas (le decodeur JPEG a pose la vignette)
    mov eax,[rbp-48]
    mov [rcx+INF_SRCW],eax
    mov eax,[rbp-56]
    mov [rcx+INF_SRCH],eax
    cmp qword [rbp-232],1
    je .jpegok
    cmp qword [rbp-232],2
    je .jpegout
    cmp qword [rbp-232],3
    je .jpegwork
    ; echec ou non supporte : detail remappe, diag0 = detail JPEG
    mov rax,[rbp-200]
    mov [rcx+INF_DIAG0],rax
    cmp byte [rbp-200],33
    je .jpegbudget
    mov dword [rcx+INF_DETAIL],78+(6<<8)
    jmp .jpegret
.jpegbudget:
    mov dword [rcx+INF_DETAIL],33+(6<<8)
.jpegret:
    mov dword [rcx+INF_FMT],'2'
    mov rax,[rbp-232]
    cmp rax,4
    je .out
    xor eax,eax
    jmp .out
.jpegok:
    mov dword [rcx+INF_DETAIL],78
    mov dword [rcx+INF_FMT],'2'
    mov rax,[rbp-80]
    sub rax,[rbp-72]
    mov [rcx+INF_DIAG0],rax
    mov rax,[rbp-104]
    mov [rcx+INF_DIAG1],rax
    mov eax,1
    jmp .out
.jpegout:
    mov dword [rcx+INF_DETAIL],16+(6<<8)
    mov dword [rcx+INF_FMT],'2'
    mov eax,2
    jmp .out
.jpegwork:
    mov rax,[rcx+INF_WORKNEED]
    add rax,[rbp-136]
    add rax,63
    and rax,-64
    mov [rcx+INF_WORKNEED],rax
    mov dword [rcx+INF_DETAIL],17+(6<<8)
    mov dword [rcx+INF_FMT],'2'
    mov eax,3
    jmp .out
.outcap:
    mov rcx,[rbp-32]
    mov dword [rcx+INF_DETAIL],16+(5<<8)
    mov eax,2
    jmp .out
.workcap:
    mov rcx,[rbp-32]
    mov rax,[rbp-144]
    mov [rcx+INF_WORKNEED],rax
    mov dword [rcx+INF_DETAIL],17+(5<<8)
    mov eax,3
    jmp .out
.unsupported:
    mov rax,[rbp-40]
    shl rax,8
    or rax,78
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .out
.budgetfail:
    xor eax,eax                 ; detail 33|etape<<8 deja pose
    jmp .out
.fail:
    mov rax,[rbp-40]
    shl rax,8
    or rax,78
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    xor eax,eax
    jmp .out
.ret0:
    xor eax,eax
    leave
    ret
.out:
    mov rbx,[rbp-520]
    mov rdi,[rbp-528]
    mov rsi,[rbp-536]
    mov r12,[rbp-544]
    mov r13,[rbp-552]
    mov r14,[rbp-560]
    mov r15,[rbp-568]
    leave
    ret

; ----------------------------------------------------------------- GRP
; Locaux : -8 buf -16 len -24 thumb -32 info -40 etape -48 unpacked
; -56 workNeed -64 pos source -72 produits -80 curseur anneau
; -88 drapeaux -96 bits restants -104 tmp -112 workSizeSauve -120 rc
DecodeGrpNative:
    push rbp
    mov rbp,rsp
    sub rsp,576
    mov [rbp-520],rbx
    mov [rbp-528],rdi
    mov [rbp-536],rsi
    mov [rbp-544],r12
    mov [rbp-552],r13
    mov [rbp-560],r14
    mov [rbp-568],r15
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov eax,r8d
    mov [rbp-24],rax
    mov [rbp-32],r9
    mov qword [rbp-40],1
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
    mov dword [rax+INF_FMT],'Z'
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],79+(1<<8)
    mov qword [rax+INF_DIAG0],0
    mov rdx,[rbp-16]
    mov [rax+INF_DIAG1],rdx
    cmp qword [rbp-8],0
    je .fail
    cmp qword [rbp-16],14
    jb .fail
    mov rax,[rbp-8]
    cmp dword [rax],'SZDD'
    jne .fail
    cmp dword [rax+4],0x3327F088
    jne .fail
    cmp byte [rax+9],0
    jne .fail
    mov eax,[rax+10]
    mov [rbp-48],rax            ; taille decompressee
    mov rcx,[rbp-32]
    mov [rcx+INF_DIAG0],rax
    cmp qword [rbp-48],18
    jb .fail
    cmp qword [rbp-48],268435456
    ja .fail
    mov qword [rbp-40],2
    mov rax,[rbp-48]
    add rax,8192
    mov [rbp-56],rax            ; workNeed
    mov rcx,[rbp-32]
    mov [rcx+INF_WORKNEED],rax
    cmp qword [rcx+INF_WORKPTR],0
    je .workcap
    cmp rax,[rcx+INF_WORKSIZE]
    ja .workcap
    cmp qword [rcx+INF_OUTPTR],0
    je .outcap
    ; budget : (decompresse + len)/4 + 4096
    mov dword [rcx+INF_DETAIL],79+(3<<8)
    mov rdx,[rbp-48]
    add rdx,[rbp-16]
    shr rdx,2
    add rdx,4096
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    mov qword [rbp-40],3
    ; anneau = espaces, curseur 4080
    mov rcx,[rbp-32]
    mov r12,[rcx+INF_WORKPTR]   ; anneau
    mov rdi,r12
    mov ecx,4096
    mov eax,0x20
    rep stosb
    lea r13,[r12+8192]          ; destination BMP
    mov rbx,[rbp-8]             ; buf
    mov qword [rbp-64],14       ; pos source
    xor r14,r14                 ; produits
    mov r15d,4080               ; curseur anneau
.flagloop:
    cmp r14,[rbp-48]
    jae .lzssdone
    mov rax,[rbp-64]
    cmp rax,[rbp-16]
    jae .fail                   ; flux tronque
    movzx eax,byte [rbx+rax]
    inc qword [rbp-64]
    mov [rbp-88],rax            ; drapeaux
    mov qword [rbp-96],8
.bitloop:
    cmp r14,[rbp-48]
    jae .lzssdone
    cmp qword [rbp-96],0
    je .flagloop
    dec qword [rbp-96]
    mov rax,[rbp-88]
    shr qword [rbp-88],1
    test eax,1
    jnz .literal
    ; match : 2 octets
    mov rax,[rbp-64]
    add rax,2
    cmp rax,[rbp-16]
    ja .fail
    mov rax,[rbp-64]
    movzx r10d,byte [rbx+rax]   ; pos bas
    movzx eax,byte [rbx+rax+1]
    add qword [rbp-64],2
    mov ecx,eax
    and ecx,0x0F
    add ecx,3                   ; longueur match
    and eax,0xF0
    shl eax,4
    or r10d,eax                 ; pos anneau
.matchloop:
    test ecx,ecx
    jz .bitloop
    cmp r14,[rbp-48]
    jae .lzssdone
    mov eax,r10d
    and eax,0xFFF
    movzx eax,byte [r12+rax]
    mov [r13+r14],al
    inc r14
    mov [r12+r15],al
    inc r15d
    and r15d,0xFFF
    inc r10d
    dec ecx
    jmp .matchloop
.literal:
    mov rax,[rbp-64]
    cmp rax,[rbp-16]
    jae .fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp-64]
    mov [r13+r14],al
    inc r14
    mov [r12+r15],al
    inc r15d
    and r15d,0xFFF
    jmp .bitloop
.lzssdone:
    mov qword [rbp-40],4
    cmp word [r13],0x4D42       ; "BM"
    jne .unsupported            ; contenu non-BMP : retour 4 etape 4
    mov qword [rbp-40],5
    mov rcx,[rbp-32]
    mov rax,[rcx+INF_WORKSIZE]
    mov [rbp-112],rax
    mov qword [rcx+INF_WORKSIZE],8192
    mov rcx,r13
    mov rdx,[rbp-48]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DecodeBmpRleNative
    mov [rbp-120],rax           ; rc
    mov rcx,[rbp-32]
    mov rax,[rbp-112]
    mov [rcx+INF_WORKSIZE],rax  ; restaure dans tous les cas
    mov eax,[rcx+INF_DETAIL]
    mov [rbp-104],rax           ; detail BMP d'origine
    cmp qword [rbp-120],1
    je .bmpok
    cmp qword [rbp-120],2
    je .bmpout
    cmp qword [rbp-120],3
    je .bmpwork
    mov rax,[rbp-104]
    mov [rcx+INF_DIAG0],rax
    cmp byte [rbp-104],33
    je .bmpbudget
    mov dword [rcx+INF_DETAIL],79+(5<<8)
    jmp .bmpret
.bmpbudget:
    mov dword [rcx+INF_DETAIL],33+(5<<8)
.bmpret:
    mov dword [rcx+INF_FMT],'Z'
    mov rax,[rbp-120]
    cmp rax,4
    je .out
    xor eax,eax
    jmp .out
.bmpok:
    mov dword [rcx+INF_DETAIL],79
    mov dword [rcx+INF_FMT],'Z'
    mov dword [rcx+INF_SCALE],1
    mov rax,[rbp-48]
    mov [rcx+INF_DIAG0],rax
    mov rax,[rbp-16]
    mov [rcx+INF_DIAG1],rax
    mov eax,1
    jmp .out
.bmpout:
    mov dword [rcx+INF_DETAIL],16+(5<<8)
    mov dword [rcx+INF_FMT],'Z'
    mov eax,2
    jmp .out
.bmpwork:
    mov rax,[rbp-56]
    add rax,1024
    mov [rcx+INF_WORKNEED],rax
    mov dword [rcx+INF_DETAIL],17+(5<<8)
    mov dword [rcx+INF_FMT],'Z'
    mov eax,3
    jmp .out
.outcap:
    mov rcx,[rbp-32]
    mov dword [rcx+INF_DETAIL],16+(2<<8)
    mov eax,2
    jmp .out
.workcap:
    mov rcx,[rbp-32]
    mov rax,[rbp-56]
    mov [rcx+INF_WORKNEED],rax
    mov dword [rcx+INF_DETAIL],17+(2<<8)
    mov eax,3
    jmp .out
.unsupported:
    mov rax,[rbp-40]
    shl rax,8
    or rax,79
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    mov eax,4
    jmp .out
.budgetfail:
    xor eax,eax                 ; detail 33|3<<8 deja pose
    jmp .out
.fail:
    mov rax,[rbp-40]
    shl rax,8
    or rax,79
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    xor eax,eax
    jmp .out
.ret0:
    xor eax,eax
    leave
    ret
.out:
    mov rbx,[rbp-520]
    mov rdi,[rbp-528]
    mov rsi,[rbp-536]
    mov r12,[rbp-544]
    mov r13,[rbp-552]
    mov r14,[rbp-560]
    mov r15,[rbp-568]
    leave
    ret

section .rdata
align 16
; Segments DHT JPEG standard (Annexe K) : DC0, AC0, DC1, AC1.
; Les 216 premiers octets (DC0+AC0) servent au gris 1 canal.
Sai2GrpDht:
    db 0xFF,0xC4,0x00,0x1F,0x00,0x00,0x01,0x05,0x01,0x01,0x01,0x01,0x01,0x01,0x00,0x00
    db 0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A
    db 0x0B
    db 0xFF,0xC4,0x00,0xB5,0x10,0x00,0x02,0x01,0x03,0x03,0x02,0x04,0x03,0x05,0x05,0x04
    db 0x04,0x00,0x00,0x01,0x7D,0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41
    db 0x06,0x13,0x51,0x61,0x07,0x22,0x71,0x14,0x32,0x81,0x91,0xA1,0x08,0x23,0x42,0xB1
    db 0xC1,0x15,0x52,0xD1,0xF0,0x24,0x33,0x62,0x72,0x82,0x09,0x0A,0x16,0x17,0x18,0x19
    db 0x1A,0x25,0x26,0x27,0x28,0x29,0x2A,0x34,0x35,0x36,0x37,0x38,0x39,0x3A,0x43,0x44
    db 0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x63,0x64
    db 0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x83,0x84
    db 0x85,0x86,0x87,0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9A,0xA2
    db 0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7,0xB8,0xB9
    db 0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5,0xD6,0xD7
    db 0xD8,0xD9,0xDA,0xE1,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF1,0xF2,0xF3
    db 0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
    db 0xFF,0xC4,0x00,0x1F,0x01,0x00,0x03,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01,0x01
    db 0x00,0x00,0x00,0x00,0x00,0x00,0x01,0x02,0x03,0x04,0x05,0x06,0x07,0x08,0x09,0x0A
    db 0x0B
    db 0xFF,0xC4,0x00,0xB5,0x11,0x00,0x02,0x01,0x02,0x04,0x04,0x03,0x04,0x07,0x05,0x04
    db 0x04,0x00,0x01,0x02,0x77,0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12
    db 0x41,0x51,0x07,0x61,0x71,0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xA1,0xB1,0xC1
    db 0x09,0x23,0x33,0x52,0xF0,0x15,0x62,0x72,0xD1,0x0A,0x16,0x24,0x34,0xE1,0x25,0xF1
    db 0x17,0x18,0x19,0x1A,0x26,0x27,0x28,0x29,0x2A,0x35,0x36,0x37,0x38,0x39,0x3A,0x43
    db 0x44,0x45,0x46,0x47,0x48,0x49,0x4A,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5A,0x63
    db 0x64,0x65,0x66,0x67,0x68,0x69,0x6A,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7A,0x82
    db 0x83,0x84,0x85,0x86,0x87,0x88,0x89,0x8A,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99
    db 0x9A,0xA2,0xA3,0xA4,0xA5,0xA6,0xA7,0xA8,0xA9,0xAA,0xB2,0xB3,0xB4,0xB5,0xB6,0xB7
    db 0xB8,0xB9,0xBA,0xC2,0xC3,0xC4,0xC5,0xC6,0xC7,0xC8,0xC9,0xCA,0xD2,0xD3,0xD4,0xD5
    db 0xD6,0xD7,0xD8,0xD9,0xDA,0xE2,0xE3,0xE4,0xE5,0xE6,0xE7,0xE8,0xE9,0xEA,0xF2,0xF3
    db 0xF4,0xF5,0xF6,0xF7,0xF8,0xF9,0xFA
section .text
