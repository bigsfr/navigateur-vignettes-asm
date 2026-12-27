; ============================================================================
; decoders.inc - decodeurs d'images 100% assembleur maison, Haswell x86-64
; Aucun appel Windows, aucune librairie : fonctions pures memoire -> BGRA.
; Convention : rcx=buf, rdx=len, r8d=thumbSize (boite max), r9=info
; info (64 octets, alloue par l'appelant) :
;   +0 srcW dword   +4 srcH dword   +8 outW dword   +12 outH dword
;   +16 outPtr qword (BGRA, outW*outH*4)   +24 workPtr qword
;   +32 workSize qword   +40 scaleDenom dword (JPEG)   +44 format dword
;   +48 outCap qword   +56 workNeeded qword
;   +64 detail dword : sous-code (octet bas, point d'echec exact) |
;       contexte<<8. PNG contexte = profondeur | type<<8 | entrelace<<16
;       (detail = sous-code|prof<<8|type<<16|entrelace<<24) ; JPEG
;       contexte = precision | ncomp<<8 | marqueur SOF<<16 ; GIF 26.
;       Sous-codes : 0 inconnu, 1 PNG signature, 2 PNG chunk pre-IDAT
;       tronque/absent, 3 PNG IEND sans IDAT, 4 PNG IHDR court,
;       5 PNG dims zero, 6 PNG dimension >65535, 7 PNG >64 Mpx,
;       8 PNG entrelace invalide, 9 PNG type invalide, 10 PNG
;       profondeur invalide, 11 PNG zlib, 12 PNG inflate, 13 PNG
;       filtre >4, 14 PNG EOF IDAT, 15 PNG huffman invalide,
;       16 outCap insuffisant, 17 workCap insuffisant, 18 JPEG
;       marqueur/EOI sans scan, 19 JPEG segment tronque/longueur,
;       20 JPEG SOF/precision non supporte (arithmetique C9-CB,
;       lossless C3, hierarchique, precision !=8), 21 JPEG dims/
;       ncomp/sampling hors limites, 22 JPEG DQT/DHT invalide,
;       23 JPEG SOS parametres, 24 JPEG scan entropie, 25 JPEG
;       finition, 26 GIF/autre, 27 WebP sans decodeur (webp.inc),
;       28 WebP conteneur, 29 WebP chunk tronque, 30 WebP VP8L
;       en-tete/dims, 31 WebP VP8L decode, 32 PNG budget depasse
;       (voir ci-dessous ; octet bas journalisable tel quel dans le
;       log par fichier, contexte PNG conserve dans les octets hauts) ;
;       70 JP2/J2K decodeur (etape<<8, jp2.inc), 71 JXL sans decodeur.
;       srcW/H poses des l'en-tete
;       (IHDR/SOF) meme si l'echec suit, pour designer le fichier.
; Retour eax : 1 ok, 0 echec/placeholder, 2 outCap insuffisant (srcW/H poses),
;               3 workSize insuffisant (workNeeded pose), 4 sans decodeur
;               (webp.inc seulement, mappe raison=7 par l'appelant)
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (convention Win64).
; v30 (log v29, dossier Tmp) : PNG captures 1920x1050 detail
; 0x00060802 et JPEG progressifs Facebook detail 0xC2030812/18 :
;  - PNG : chunk ancillary tronque/surestime pre-IDAT ou entre IDAT
;    -> recherche d'un IHDR/IDAT intact (CRC exact) derriere lui ;
;    donnees brutes completes sans bloc final/Adler/IEND -> defiltre.
;  - JPEG : apres un scan decode, EOF sans EOI / segment tronque /
;    entropie du scan suivant -> finition de l'image partielle.
; Budget dur PNG par fichier (log v30 : 2 workers bloques 46 s+ sur
; captures 1920x1050, generation jamais terminee ; causes prouvees au
; harnais : scan de recuperation quadratique sur faux candidats IDAT
; repetes (CRC32 bit a bit sur ~tout le fichier par candidat), blocs
; inflate vides fixes/dynamiques repetes (HuffBuild par bloc, ~14 us
; le bloc fixe vide, 1,6 M blocs dans 2 Mio = 22 s), longueur IDAT
; surdeclaree lue hors fichier par les refills rapides (blocs stored
; vides sur le residu du buffer, borne = longueur declaree jusqu'a
; 2^31, pas la taille du fichier). Correctifs, compteurs decrements,
; depassement = echec raison 3 detail sous-code 32, jamais de
; defiltrage de tolerance apres depassement :
;  - longueur IDAT bornee a la fin du fichier (premier IDAT et
;    PngNextByte) : aucun refill ne lit hors fichier ;
;  - blocs inflate <= 8192 + min(taille brute>>12, 24576) (<=32768) ;
;    symboles compresses <= taille brute + blocs + 4096 (un symbole
;    legitime produit >=1 octet brut, EOB compte par bloc) ;
;  - recuperation : unites = min(8*taille fichier + 4 Mio, 256 Mio),
;    couts position scannee 4, octet CRC32 1 (table, deduit en bloc
;    avant le CRC), construction table 4096/scan a candidat,
;    transition de chunk 16. Legitime : positions+CRC <= ~5x fichier.
; Locaux cadre PNG : -440 budget blocs, -448 budget recuperation,
; -456 budget symboles, -464 drapeau budget depasse.
; v20 (debit, sortie bit-identique a v19) :
;  - IDCT JPEG n=8 et n=4 AVX2, accumulateurs 64 bits (vpmuldq), meme
;    matrice entiere, memes arrondis (8192 puis >>14) et clamp exact.
;  - Conversion couleur JPEG AVX2 8 pixels (YCbCr/gris/RGB, pas
;    d'echantillonnage 1, 1/2, 1/4), memes formules entieres.
;  - Inflate PNG : boucle compressee en registres, lookahead 10 bits
;    inline, refill 32 bits, copie de match par mots quand dist>=4.
; ============================================================================
%define INF_SRCW 0
%define INF_SRCH 4
%define INF_OUTW 8
%define INF_OUTH 12
%define INF_OUTPTR 16
%define INF_WORKPTR 24
%define INF_WORKSIZE 32
%define INF_SCALE 40
%define INF_FMT 44
%define INF_OUTCAP 48
%define INF_WORKNEED 56
%define INF_DETAIL 64
; v32 budget dur par fichier, commun a TOUS les decodeurs (log v31
; gen24 : 3 workers coinces 4,9 s sur les 3 derniers fichiers, log
; coupe sans watchdog ni EXCEPTION ; aucun budget JPEG/GIF/WebP/SVG/
; AVIF/natif n'existait, seul PNG avait le sien detail 32).
; info+72 budget unites restantes (i64), info+80 deadline rdtsc (u64),
; info+88 diag0, info+96 diag1 (diagnostic point d'echec, journalise).
; L'appelant (main DecodeThumb) initialise une fois par fichier et
; partage entre EXIF/complet/retries/routes ; si info+72==0 a l'entree
; (harnais), le decodeur initialise le defaut. Depassement (unites ou
; deadline) = retour 0, detail sous-code 33 (contexte conserve),
; placeholder raison=3 journalise + bilan detail 33. Les unites bornent
; les iterations de facon deterministe, la deadline rdtsc (~3 s a
; 3,3 GHz, verifiee tous les ~1M unites) borne le temps reel quelle
; que soit l'amplification (scans x blocs, chaines LZW, segments...).
%define INF_BUDGET 72
%define INF_DEADLINE 80
%define INF_DIAG0 88
%define INF_DIAG1 96
%define BUDGET_UNITS 300000000
%define BUDGET_TICKS 10000000000

; BudgetInit(rcx=info) : defaut si non initialise par l'appelant.
; Preserve tout sauf rax (rcx/rdx = buf/len vivants chez l'appelant).
BudgetInit:
    cmp qword [rcx+INF_BUDGET],0
    jne .done
    push rcx
    push rdx
    mov qword [rcx+INF_BUDGET],BUDGET_UNITS
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,BUDGET_TICKS
    add rax,rdx
    mov rcx,[rsp+8]
    mov [rcx+INF_DEADLINE],rax
    pop rdx
    pop rcx
.done:
    ret

; BudgetCharge(rcx=info, rdx=unites) -> eax 1 ok / 0 depasse (detail 33)
; Preserve tout sauf rax.
BudgetCharge:
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[rcx+INF_BUDGET]
    mov r8,rax
    sub rax,rdx
    mov [rcx+INF_BUDGET],rax
    test rax,rax
    js .over
    mov r9,rax
    shr r8,20
    shr r9,20
    cmp r8,r9
    je .ok                  ; deadline verifiee tous les ~1M unites
    cmp qword [rcx+INF_DEADLINE],0
    je .ok
    mov r8,rcx
    rdtsc
    shl rdx,32
    or rax,rdx
    cmp rax,[r8+INF_DEADLINE]
    jae .over2
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over2:
    mov rcx,r8
.over:
    mov byte [rcx+INF_DETAIL],33
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret

; ---------------------------------------------------------------- GIF LZW
; DecodeGifNative : premiere image, transparence, entrelacement.
; work : prefix int32[4096] @0, suffix byte[4096] @16384, pile @20480
DecodeGifNative:
    push rbp
    mov rbp,rsp
    sub rsp,512
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-8]               ; buf (rcx ecrase par l'appel)
    mov rdx,[rbp-16]              ; len
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],26  ; GIF/autre (contexte nul)
    mov qword [rbp-88],-1          ; index transparent
    mov qword [rbp-48],0           ; GCT
    mov qword [rbp-56],0
    cmp rdx,13
    jb .fail
    cmp dword [rcx],0x38464947     ; "GIF8"
    jne .fail
    cmp byte [rcx+4],'7'
    je .verok
    cmp byte [rcx+4],'9'
    jne .fail
.verok:
    cmp byte [rcx+5],'a'
    jne .fail
    movzx eax,word [rcx+6]
    mov [rbp-64],rax               ; largeur ecran logique
    movzx eax,word [rcx+8]
    mov [rbp-72],rax
    mov [rbp-320],rax             ; logical screen height
    mov rax,[rbp-64]
    mov [rbp-312],rax            ; logical screen width
    cmp qword [rbp-64],0
    je .fail
    cmp qword [rbp-72],0
    je .fail
    cmp qword [rbp-64],16384
    ja .fail
    cmp qword [rbp-72],16384
    ja .fail
    mov rax,[rbp-32]
    mov edx,[rbp-64]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx       ; GrowBuffer needs the requested dimensions
    mov edx,[rbp-72]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'F'
    ; capacite sortie
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    cmp rax,67108864             ; logical canvas also bounded
    ja .fail
    shl rax,2
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    cmp qword [rcx+INF_WORKSIZE],32768
    jb .worksmall
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+10]        ; packed LSD
    mov qword [rbp-40],13          ; pos
    test eax,0x80
    jz .blocks
    and eax,7
    mov ecx,eax
    mov eax,2
    shl rax,cl                     ; couleurs = 2^(n+1)
    mov [rbp-56],rax
    mov rcx,[rbp-8]
    add rcx,13
    mov [rbp-48],rcx
    mov rax,[rbp-56]
    lea rax,[rax*2+rax]            ; *3 octets
    add [rbp-40],rax
.blocks:
    mov rcx,[rbp-32]
    mov edx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-40]
    cmp eax,0x3B
    je .fail
    cmp eax,0x21
    je .ext
    cmp eax,0x2C
    je .image
    jmp .fail
.ext:
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-40]
    cmp eax,0x01                 ; Plain Text consumes preceding GCE
    jne .maybe_gce
    mov qword [rbp-88],-1
    jmp .skipsub
.maybe_gce:
    cmp eax,0xF9
    jne .skipsub
    ; GCE : taille 4, packed, delai(2), index transparent, terminateur
    mov rax,[rbp-40]
    add rax,6
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    cmp byte [rcx],4
    jne .skipsub
    mov qword [rbp-88],-1        ; latest GCE replaces prior flags
    movzx eax,byte [rcx+1]
    test eax,1
    jz .gcedone
    movzx eax,byte [rcx+4]
    mov [rbp-88],rax
.gcedone:
    add qword [rbp-40],6
    jmp .blocks
.skipsub:
    call GifSkipSub
    test eax,eax
    jz .fail
    jmp .blocks
.image:
    mov rax,[rbp-40]
    add rax,9
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx eax,word [rcx]
    mov [rbp-328],rax            ; frame left
    movzx eax,word [rcx+2]
    mov [rbp-336],rax            ; frame top
    movzx eax,word [rcx+4]
    mov [rbp-64],rax               ; largeur image
    movzx eax,word [rcx+6]
    mov [rbp-72],rax
    cmp qword [rbp-64],0
    je .fail
    cmp qword [rbp-72],0
    je .fail
    cmp qword [rbp-64],16384        ; v23 taille image re-testee
    ja .fail
    cmp qword [rbp-72],16384
    ja .fail
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    cmp rax,67108864                ; v23 plafond 64 Mpx
    ja .fail
    mov rax,[rbp-328]
    add rax,[rbp-64]
    cmp rax,[rbp-312]
    ja .fail
    mov rax,[rbp-336]
    add rax,[rbp-72]
    cmp rax,[rbp-320]
    ja .fail
    mov rax,[rbp-32]
    mov edx,[rbp-312]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-320]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    shl rax,2
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx eax,byte [rcx+8]         ; packed image
    add qword [rbp-40],9
    mov qword [rbp-80],0
    test eax,0x40
    jz .nointer
    mov qword [rbp-80],1
.nointer:
    mov rcx,[rbp-48]
    mov [rbp-104],rcx              ; palette = GCT par defaut
    mov rcx,[rbp-56]
    mov [rbp-112],rcx
    test eax,0x80
    jz .palok
    and eax,7
    mov ecx,eax
    mov eax,2
    shl rax,cl
    mov [rbp-112],rax
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    mov [rbp-104],rcx
    mov rax,[rbp-112]
    lea rax,[rax*2+rax]
    add [rbp-40],rax
.palok:
    cmp qword [rbp-104],0
    je .fail
    mov rax,[rbp-40]              ; palette entiere dans le fichier
    cmp rax,[rbp-16]              ; (avant : lecture hors fichier si
    ja .fail                      ;  palette tronquee, palconv)
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]       ; taille min code LZW
    inc qword [rbp-40]
    cmp eax,2
    jb .fail
    cmp eax,8
    ja .fail
    mov [rbp-120],rax
    ; etat LZW
    mov ecx,eax
    mov eax,1
    shl rax,cl
    mov [rbp-136],rax              ; clear
    inc rax
    mov [rbp-144],rax              ; eoi
    inc rax
    mov [rbp-152],rax              ; prochain code
    mov rax,[rbp-120]
    inc rax
    mov [rbp-128],rax              ; taille code courante
    mov qword [rbp-184],0          ; reste sous-bloc
    mov qword [rbp-192],0          ; bitbuf
    mov qword [rbp-200],0          ; bitcnt
    mov qword [rbp-208],-1         ; code precedent
    mov qword [rbp-224],0          ; pixels emis
    mov qword [rbp-232],0          ; x
    mov qword [rbp-240],0          ; y
    mov qword [rbp-248],0          ; passe entrelacement
    mov qword [rbp-256],1          ; pas y (non entrelace)
    mov qword [rbp-296],0          ; budget : codes depuis dernier flush
    mov qword [rbp-304],0          ; budget : somme longueurs chaines
    ; palette BGRA preconvertie work+24576 (256 dwords)
    xor r10d,r10d
.palconv:
    cmp r10d,256
    jae .palconvdone
    cmp r10,[rbp-112]
    jae .palblack
    mov rax,r10
    lea rax,[rax*2+rax]
    add rax,[rbp-104]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+1]
    movzx r9d,byte [rax+2]
    mov eax,r9d
    mov ecx,r8d
    shl ecx,8
    or eax,ecx
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    jmp .palstore
.palblack:
    mov eax,0xFF000000
.palstore:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov [rcx+r10*4+24576],eax
    inc r10d
    jmp .palconv
.palconvdone:
    ; Full-canvas frame overwrites every pixel; do not perform a redundant fill.
    mov rax,[rbp-64]
    cmp rax,[rbp-312]
    jne .canvas_fill
    mov rax,[rbp-72]
    cmp rax,[rbp-320]
    je .canvas_ready
.canvas_fill:
    mov rdx,[rbp-312]
    imul rdx,[rbp-320]
    shl rdx,2
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .fail
    ; Transparent canvas: active transparency index, alpha zero. Opaque
    ; background: use the GIF logical-screen global background colour.
    xor eax,eax
    mov rdx,[rbp-88]
    cmp rdx,[rbp-112]
    jae .canvas_opaque
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov eax,[rcx+rdx*4+24576]
    and eax,0x00ffffff
    jmp .canvas_store
.canvas_opaque:
    cmp qword [rbp-48],0
    je .canvas_store
    mov rcx,[rbp-8]
    movzx edx,byte [rcx+11]
    cmp rdx,[rbp-56]
    jae .canvas_store
    lea rdx,[rdx*2+rdx]
    add rdx,[rbp-48]
    movzx eax,byte [rdx]
    shl eax,16
    movzx ecx,byte [rdx+1]
    shl ecx,8
    or eax,ecx
    movzx ecx,byte [rdx+2]
    or eax,ecx
    or eax,0xff000000
.canvas_store:
    mov [rbp-352],rdi
    mov rcx,[rbp-32]
    mov rdi,[rcx+INF_OUTPTR]
    mov rcx,[rbp-312]
    imul rcx,[rbp-320]
    cld
    rep stosd
    mov rdi,[rbp-352]
.canvas_ready:
    call .row_pointer
    cmp qword [rbp-80],0
    je .lzwloop
    mov qword [rbp-256],8
.lzwloop:
    ; lire un code
    mov rax,[rbp-200]
    cmp rax,[rbp-128]
    jae .havebits
    cmp rax,24
    ja .slowbyte
    cmp qword [rbp-184],4
    jb .slowbyte
    mov rax,[rbp-40]
    lea rcx,[rax+4]
    cmp rcx,[rbp-16]
    ja .slowbyte
    mov rcx,[rbp-8]
    mov eax,[rcx+rax]
    mov rcx,[rbp-200]
    shl rax,cl
    or [rbp-192],rax
    add qword [rbp-200],32
    add qword [rbp-40],4
    sub qword [rbp-184],4
    jmp .lzwloop
.slowbyte:
    call GifNextByte
    cmp rax,-1
    je .fail
    mov rcx,[rbp-200]
    shl rax,cl
    or [rbp-192],rax
    add qword [rbp-200],8
    jmp .lzwloop
.havebits:
    mov ecx,[rbp-128]
    mov eax,1
    shl rax,cl
    dec rax
    and rax,[rbp-192]
    mov [rbp-264],rax              ; code
    mov rcx,[rbp-128]
    mov rax,[rbp-192]
    shr rax,cl
    mov [rbp-192],rax
    mov rax,[rbp-128]
    sub [rbp-200],rax
    mov rax,[rbp-264]
    cmp rax,[rbp-136]
    je .clear
    cmp rax,[rbp-144]
    je .done
    ; construire la chaine dans la pile work+20480, longueur [rbp-272]
    mov qword [rbp-272],0
    cmp qword [rbp-208],-1
    je .firstcode
    mov rax,[rbp-264]
    cmp rax,[rbp-152]
    jb .known
    je .kwkwk
    jmp .fail
.kwkwk:
    ; chaine = chaine(prev) + premier caractere de chaine(prev)
    mov rax,[rbp-216]
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov [rcx+20480],al
    mov qword [rbp-272],1
    mov rax,[rbp-208]
    jmp .chain
.known:
    mov rax,[rbp-264]
.chain:
    ; remonter le dictionnaire : rax=code, empiler suffixes
    cmp rax,[rbp-136]
    jb .chainend
    cmp rax,4096
    jae .fail
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    movzx edx,byte [rcx+rax+16384]
    mov r8,[rbp-272]
    mov [rcx+r8+20480],dl
    inc qword [rbp-272]
    cmp qword [rbp-272],4096
    ja .fail
    mov eax,[rcx+rax*4]            ; prefixe
    movsxd rax,eax
    cmp rax,-1
    je .fail
    jmp .chain
.chainend:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov r8,[rbp-272]
    mov [rcx+r8+20480],al
    inc qword [rbp-272]
    mov [rbp-216],rax              ; premier caractere (dernier empile)
    jmp .emit
.firstcode:
    mov rax,[rbp-264]
    cmp rax,[rbp-136]
    jae .fail
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov [rcx+20480],al
    mov qword [rbp-272],1
    mov [rbp-216],rax
.emit:
    ; emettre la chaine a l'envers
    mov rax,[rbp-272]
.emitloop:
    test rax,rax
    jz .emitdone
    dec rax
    mov [rbp-280],rax
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    movzx eax,byte [rcx+rax+20480]
    mov [rbp-288],rax              ; index couleur
    ; position sortie
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    cmp [rbp-224],rax
    jae .emitdone
    mov rax,[rbp-232]
    mov rcx,[rbp-344]            ; row pointer computed once per row
    lea rcx,[rcx+rax*4]
    mov rax,[rbp-288]
    mov rdx,[rbp-32]
    mov rdx,[rdx+INF_WORKPTR]
    mov eax,[rdx+rax*4+24576]
    mov [rcx],eax
    mov rax,[rbp-288]
    cmp rax,[rbp-88]
    jne .pxdone
    mov byte [rcx+3],0
.pxdone:
    inc qword [rbp-224]
    inc qword [rbp-232]
    mov rax,[rbp-232]
    cmp rax,[rbp-64]
    jb .nextpx
    mov qword [rbp-232],0
    mov rax,[rbp-256]
    add [rbp-240],rax
    mov rax,[rbp-240]
    cmp rax,[rbp-72]
    jb .newrow
    cmp qword [rbp-80],0
    je .nextpx
.passnext:
    inc qword [rbp-248]
    mov rax,[rbp-248]
    cmp rax,1
    je .pass1
    cmp rax,2
    je .pass2
    cmp rax,3
    je .pass3
    jmp .nextpx
.pass1:
    mov qword [rbp-240],4
    mov qword [rbp-256],8
    jmp .passcheck
.pass2:
    mov qword [rbp-240],2
    mov qword [rbp-256],4
    jmp .passcheck
.pass3:
    mov qword [rbp-240],1
    mov qword [rbp-256],2
.passcheck:
    ; petite hauteur : une passe demarrant a y>=hauteur n'a aucune
    ; rangee dans le flux, la sauter (sinon rangee hors image qui
    ; consomme des pixels et decale toutes les rangees suivantes)
    mov rax,[rbp-240]
    cmp rax,[rbp-72]
    jb .newrow
    jmp .passnext
.newrow:
    call .row_pointer
.nextpx:
    mov rax,[rbp-280]
    jmp .emitloop
.emitdone:
    ; budget LZW : chaine jusqu'a 4096 par code, codes jusqu'a
    ; taille fichier*8/3 : amplification bornee par flush periodique
    mov rax,[rbp-272]
    add [rbp-304],rax
    inc qword [rbp-296]
    cmp qword [rbp-296],1024
    jb .budgetok
    cmp qword [rbp-304],1048576
    jae .budgetflush
    cmp qword [rbp-296],65536
    jb .budgetok
.budgetflush:
    mov rcx,[rbp-32]
    mov rdx,[rbp-304]
    add rdx,[rbp-296]
    shl rdx,2
    call BudgetCharge
    test eax,eax
    jz .fail
    mov qword [rbp-296],0
    mov qword [rbp-304],0
.budgetok:
    ; ajouter au dictionnaire : prefixe=prev, suffixe=premier car. chaine
    cmp qword [rbp-208],-1
    je .noprev
    mov rax,[rbp-152]
    cmp rax,4096
    jae .noprev
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-208]
    mov [rcx+rax*4],edx
    mov rdx,[rbp-216]
    mov [rcx+rax+16384],dl
    inc qword [rbp-152]
    ; augmenter taille code si prochain code atteint la limite
    mov ecx,[rbp-128]
    mov eax,1
    shl rax,cl
    cmp [rbp-152],rax
    jb .noprev
    cmp qword [rbp-128],12
    jae .noprev
    inc qword [rbp-128]
.noprev:
    mov rax,[rbp-264]
    mov [rbp-208],rax
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    cmp [rbp-224],rax
    jae .done
    jmp .lzwloop
.clear:
    inc qword [rbp-296]
    cmp qword [rbp-296],65536
    jb .clearok
    mov rcx,[rbp-32]
    mov edx,262144
    call BudgetCharge
    test eax,eax
    jz .fail
    mov qword [rbp-296],0
.clearok:
    mov rax,[rbp-144]
    inc rax
    mov [rbp-152],rax
    mov rax,[rbp-120]
    inc rax
    mov [rbp-128],rax
    mov qword [rbp-208],-1
    jmp .lzwloop
.done:
    mov rax,[rbp-64]
    imul rax,[rbp-72]
    cmp [rbp-224],rax
    jb .fail
    mov eax,1
    leave
    ret
.row_pointer:
    mov rax,[rbp-240]
    add rax,[rbp-336]
    imul rax,[rbp-312]
    add rax,[rbp-328]
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_OUTPTR]
    lea rcx,[rcx+rax*4]
    mov [rbp-344],rcx
    ret
.outsmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],16   ; outCap
    mov eax,2
    leave
    ret
.worksmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],17   ; workCap
    mov qword [rax+INF_WORKNEED],32768
    mov eax,3
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; GifNextByte : cadre DecodeGifNative (rbp chaine) -> rax octet ou -1
GifNextByte:
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov rax,[rbp]                  ; rbp appelant
    cmp qword [rax-184],0
    jne .have
    mov rcx,[rax-40]
    cmp rcx,[rax-16]
    jae .eof
    mov rdx,[rax-8]
    movzx ecx,byte [rdx+rcx]
    inc qword [rax-40]
    test ecx,ecx
    jz .eof
    mov [rax-184],rcx
.have:
    mov rcx,[rax-40]
    cmp rcx,[rax-16]
    jae .eof
    mov rdx,[rax-8]
    movzx eax,byte [rdx+rcx]
    mov rcx,[rbp]
    inc qword [rcx-40]
    dec qword [rcx-184]
    leave
    ret
.eof:
    mov rax,-1
    leave
    ret

; GifSkipSub : cadre DecodeGifNative -> eax 1/0
GifSkipSub:
    push rbp
    mov rbp,rsp
    sub rsp,48
.loop:
    mov rax,[rbp]
    mov rcx,[rax-40]
    cmp rcx,[rax-16]
    jae .fail
    mov rdx,[rax-8]
    movzx ecx,byte [rdx+rcx]
    inc qword [rax-40]
    test ecx,ecx
    jz .ok
    add [rax-40],rcx
    mov rcx,[rax-40]
    cmp rcx,[rax-16]
    ja .fail
    jmp .loop
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; ---------------------------------------------------------------- PNG
; Inflate maison (RFC1951) + filtres + types couleur 0/2/3/4/6,
; profondeurs 1/2/4/8/16, entrelacement Adam7, palette + tRNS palette.
; work : tables Huffman @0 (lit), @4096 (dist), @8192 (codelen),
;        longueurs @12288 (320 octets), donnees brutes defiltrees @65536
; Table Huffman (4096 o) : counts dword[17] @0 (indexe par longueur 1..16),
;        symbols word[320] @128, first_code dword[16] @768 (v43),
;        first_index dword[16] @832 (v43, ex-zone codes jamais relue),
;        lookahead 1024 mots packes len|symbole<<4 @1408
%define HUFF_LIT 0
%define HUFF_DIST 4096
%define HUFF_CL 8192
%define PNG_RAW 65536
%define PNG_MTAB 16384

; HuffBuild(rcx=table, rdx=longueurs byte[], r8d=n) - pur, sans appel
HuffBuild:
    ; v34 proto : tri par comptage en une passe + remplissage
    ; lookahead resserre. Meme interface/layout, ecrase rax,rcx,rdx,
    ; r8-r11 (sous-ensemble de l'ancien), preserve le reste.
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx                ; table
    mov [rbp-16],rdx               ; longueurs
    mov [rbp-24],r8                ; n
    ; zero counts @0..128 et lookahead @1408..3456 seulement
    vpxor ymm0,ymm0,ymm0
    xor eax,eax
.z1:
    vmovdqu [rcx+rax],ymm0
    add rax,32
    cmp rax,128
    jb .z1
    lea r9,[rcx+1408]
    xor eax,eax
.z2:
    vmovdqu [r9+rax],ymm0
    add rax,32
    cmp rax,2048
    jb .z2
    vzeroupper
    ; compter les longueurs
    xor r10d,r10d
.cnt:
    cmp r10,[rbp-24]
    jae .cntdone
    mov rax,[rbp-16]
    movzx eax,byte [rax+r10]
    cmp eax,15
    ja .nextcnt
    test eax,eax
    jz .nextcnt
    mov rcx,[rbp-8]
    inc dword [rcx+rax*4]
.nextcnt:
    inc r10
    jmp .cnt
.cntdone:
    ; next_code[len] en [rbp-128+len*4], offset[len] en [rbp-192+len*4]
    lea r9,[rbp-192]
    xor eax,eax
    mov ecx,32
.zstack:
    mov dword [r9+rax*4],0
    inc rax
    cmp rax,32
    jb .zstack
    xor r10d,r10d                  ; code
    xor r11d,r11d                  ; offset cumule
    mov ecx,1                      ; len
.ncloop:
    cmp ecx,15
    ja .ncdone
    mov rax,[rbp-8]
    mov eax,[rax+rcx*4-4]          ; counts[len-1]
    add r10d,eax
    shl r10d,1
    lea rax,[rbp-128]
    mov [rax+rcx*4],r10d           ; next_code[len]
    mov rax,[rbp-8]
    mov eax,[rax+rcx*4]            ; counts[len]
    lea r9,[rbp-192]
    mov [r9+rcx*4],r11d            ; offset[len]
    add r11d,eax
    inc ecx
    jmp .ncloop
.ncdone:
    ; v43 : first_code/first_index pour le decodage canonique rapide
    ; des codes >10 bits (PngHuffLongReg), copies avant mutation
    mov rcx,[rbp-8]
    xor r10d,r10d
.fcloop:
    cmp r10d,16
    jae .fcdone
    lea rax,[rbp-128]
    mov eax,[rax+r10*4]
    mov [rcx+r10*4+768],eax
    lea rax,[rbp-192]
    mov eax,[rax+r10*4]
    mov [rcx+r10*4+832],eax
    inc r10d
    jmp .fcloop
.fcdone:
    ; une passe : symboles tries, lookahead
    xor r10d,r10d                  ; i
.symloop:
    cmp r10,[rbp-24]
    jae .done
    mov rax,[rbp-16]
    movzx eax,byte [rax+r10]       ; len
    test eax,eax
    jz .next
    cmp eax,15
    ja .next
    mov [rbp-32],rax               ; len
    lea r9,[rbp-192]
    mov edx,[r9+rax*4]             ; offset[len]
    inc dword [r9+rax*4]
    mov rcx,[rbp-8]
    mov [rcx+rdx*2+128],r10w       ; symbols[offset]=i
    lea r9,[rbp-128]
    mov edx,[r9+rax*4]             ; code
    inc dword [r9+rax*4]
    ; v43 : codes[i] jamais relu, zone @768 = first_code
    cmp rax,10
    ja .next
    ; base = reverse_len(code) via rev4 sur x=code<<(10-len)
    mov [rbp-40],rdx               ; code
    mov ecx,10
    sub rcx,rax
    mov eax,edx
    shl eax,cl                     ; x (10 bits)
    mov [rbp-48],rax
    lea r9,[pngRev4]
    mov edx,eax
    and edx,15
    movzx edx,byte [r9+rdx]
    shl edx,6
    mov rax,[rbp-48]
    shr rax,4
    and eax,15
    movzx eax,byte [r9+rax]
    shl eax,2
    or edx,eax
    mov rax,[rbp-48]
    shr rax,8
    movzx eax,byte [r9+rax]
    shr eax,2
    or edx,eax                     ; base
    mov [rbp-56],rdx               ; base
    mov rax,r10
    shl rax,4
    or rax,[rbp-32]                ; entree len|symbole<<4
    mov rdx,[rbp-32]
    mov r9d,1
    mov ecx,edx
    inc ecx
    shl r9,cl                      ; pas en octets = 2^(len+1)
    mov ecx,10
    sub rcx,rdx
    mov edx,1
    shl rdx,cl                     ; repetitions = 2^(10-len)
    mov rcx,[rbp-8]
    mov r11,[rbp-56]
    lea rcx,[rcx+r11*2+1408]       ; ptr lookahead
.fill:
    mov [rcx],ax
    add rcx,r9
    dec rdx
    jnz .fill
.next:
    inc r10
    jmp .symloop
.done:
    leave
    ret

; PngChunkPlausible(rcx=pos chunk) -> eax 1/0 : en-tete chunk plausible
; a pos (type 4 lettres ASCII, longueur tenant dans le fichier sauf
; IDAT/IEND). Cadre PNG r12. Preserve rbx,rbp,rdi,rsi,r10,r12-r15
; (r10 = bits voulus de PngRefillReg, vivant a travers PngNextByte).
PngChunkPlausible:
    push r10
    mov rax,rcx
    add rax,8
    cmp rax,[r12-16]
    ja .no
    mov rdx,[r12-8]
    add rdx,rcx
    xor r10d,r10d
.letter:
    cmp r10d,4
    jae .lettersok
    movzx eax,byte [rdx+r10+4]
    cmp eax,'A'
    jb .no
    cmp eax,'Z'
    jbe .letterok
    cmp eax,'a'
    jb .no
    cmp eax,'z'
    ja .no
.letterok:
    inc r10d
    jmp .letter
.lettersok:
    cmp dword [rdx+4],0x54414449   ; IDAT : longueur tronquee toleree
    je .yes
    cmp dword [rdx+4],0x444E4549   ; IEND
    je .yes
    movzx eax,byte [rdx]
    shl eax,8
    movzx r10d,byte [rdx+1]
    or eax,r10d
    shl eax,8
    movzx r10d,byte [rdx+2]
    or eax,r10d
    shl eax,8
    movzx r10d,byte [rdx+3]
    or eax,r10d
    add rax,rcx
    add rax,12
    cmp rax,[r12-16]
    ja .no
.yes:
    mov eax,1
    pop r10
    ret
.no:
    xor eax,eax
    pop r10
    ret

; PngScanChunk(rcx=pos type min, r8d=type dword) -> rax pos chunk ou -1
; Recuperation v30 : cherche un chunk du type demande dont l'en-tete
; est intact (longueur tenant dans le fichier, CRC32 type+donnees
; exact) a partir de la position de type rcx. Sert quand un chunk
; ancillary pre-IDAT ou entre IDAT declare une longueur hors fichier
; ou surestimee (captures 1920x1050 du log v29, detail 0x00060802) :
; l'IDAT intact derriere est retrouve au lieu du placeholder.
; Cadre PNG r12. Preserve rbx,rbp,rdi,rsi,r10,r12-r15 (r10 vivant
; chez PngRefillReg a travers PngNextByte). Budget recuperation
; [r12-448] decremente (position 4, octet CRC 1, table 4096) ;
; depassement : detail 32 + drapeau [r12-464], retour -1. CRC32 par
; table construite en pile (1024 o sous les locaux) au premier
; candidat : le CRC bit a bit rendait le scan quadratique en temps
; sur faux candidats repetes, le budget borne le total dans tous
; les cas (faux candidats, CRC collisionnant, scans repetes).
PngScanChunk:
    push rbp
    mov rbp,rsp
    sub rsp,1088                  ; locaux -8..-64, table CRC a rsp
    mov [rbp-48],r10              ; r10 preserve (compteur CRC ici)
    mov [rbp-8],rcx               ; position de type courante
    mov [rbp-16],r8               ; type cherche
    mov qword [rbp-56],0          ; table CRC pas encore construite
.loop:
    sub qword [r12-448],4         ; budget : position scannee
    js .budget
    mov rax,[rbp-8]
    add rax,4
    cmp rax,[r12-16]
    ja .notfound
    mov rcx,[r12-8]
    add rcx,[rbp-8]
    mov eax,[rbp-16]
    cmp [rcx],eax
    jne .next
    ; candidat : debut chunk = type-4, longueur BE a candidat
    mov rax,[rbp-8]
    sub rax,4
    mov [rbp-24],rax              ; candidat
    mov rcx,[r12-8]
    add rcx,rax
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    cmp eax,0x7FFFFFFF
    ja .next
    mov [rbp-32],rax              ; longueur
    add rax,[rbp-24]
    add rax,12
    cmp rax,[r12-16]
    ja .next                      ; chunk candidat hors fichier
    ; budget : longueur CRC deduite en bloc avant de la payer
    mov rax,[rbp-32]
    add rax,4
    sub [r12-448],rax
    js .budget
    cmp qword [rbp-56],0
    jne .crctableok
    sub qword [r12-448],4096      ; budget : construction table
    js .budget
    mov qword [rbp-56],1
    xor r8d,r8d                   ; i = 0..255
.tabloop:
    cmp r8d,256
    jae .crctableok
    mov eax,r8d
    mov ecx,8
.tabbit:
    mov edx,eax
    and edx,1
    shr eax,1
    test edx,edx
    jz .tabnext
    xor eax,0xEDB88320
.tabnext:
    dec ecx
    jnz .tabbit
    lea rcx,[rsp]
    mov [rcx+r8*4],eax
    inc r8d
    jmp .tabloop
.crctableok:
    ; CRC32 (type+donnees) par table, chemin de recuperation seul
    mov eax,0xFFFFFFFF
    xor r10d,r10d
.crcloop:
    mov rcx,[rbp-32]
    add rcx,4
    cmp r10,rcx
    jae .crcdone
    mov rcx,[r12-8]
    add rcx,[rbp-8]
    movzx edx,byte [rcx+r10]
    xor edx,eax
    and edx,0xFF
    shr eax,8
    lea rcx,[rsp]
    xor eax,[rcx+rdx*4]
    inc r10
    jmp .crcloop
.crcdone:
    xor eax,0xFFFFFFFF
    mov [rbp-40],rax              ; CRC calcule
    mov rcx,[r12-8]
    add rcx,[rbp-8]
    add rcx,4
    add rcx,[rbp-32]              ; CRC stocke BE
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    cmp rax,[rbp-40]
    je .found
.next:
    inc qword [rbp-8]
    jmp .loop
.found:
    mov rax,[rbp-24]
    mov r10,[rbp-48]
    leave
    ret
.notfound:
    mov rax,-1
    mov r10,[rbp-48]
    leave
    ret
.budget:
    mov rax,[r12-32]
    mov byte [rax+INF_DETAIL],32  ; budget recuperation depasse
    mov qword [r12-464],1
    mov rax,-1
    mov r10,[rbp-48]
    leave
    ret

; PngNextByte : cadre DecodePngNative -> rax octet ou -1
; Gere la traversee des chunks IDAT.
; Locaux PNG : -40 pos, -48 reste chunk IDAT, -56 fin donnees chunk
PngNextByte:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov rax,r12
    cmp qword [rax-48],0
    jne .have
.nextchunk:
    ; chunk suivant : pos = fin donnees + 4 (CRC)
    mov rcx,[rax-56]
    add rcx,4
    mov [rax-40],rcx
.chunkloop:
    sub qword [r12-448],16        ; budget : transition de chunk
    js .budget
    mov rax,r12
    mov rcx,[rax-40]
    add rcx,8
    cmp rcx,[rax-16]
    ja .eof
    mov rdx,[rax-8]
    add rdx,[rax-40]
    ; longueur BE
    movzx ecx,byte [rdx]
    shl ecx,8
    movzx r8d,byte [rdx+1]
    or ecx,r8d
    shl ecx,8
    movzx r8d,byte [rdx+2]
    or ecx,r8d
    shl ecx,8
    movzx r8d,byte [rdx+3]
    or ecx,r8d
    mov [rbp-8],rcx                ; longueur chunk
    cmp dword [rdx+4],0x54414449   ; "IDAT"
    je .idat
    cmp dword [rdx+4],0x444E4549   ; "IEND"
    je .eof
    ; chunk non-IDAT entre IDAT : longueur declaree hors fichier =
    ; chunk tronque (detail 2, pas EOF IDAT generique). v30 : avant
    ; d'abandonner, chercher un IDAT intact (CRC exact) derriere le
    ; chunk tronque/surestime et reprendre l'inflate dessus.
    mov rax,r12
    mov rcx,[rax-40]
    add rcx,12
    add rcx,[rbp-8]
    cmp rcx,[rax-16]
    ja .truncchunk
    ; longueur tient, mais l'en-tete suivant est-il plausible ? Sinon
    ; longueur surestimee ayant avale l'en-tete IDAT : recuperer.
    mov [rbp-16],rcx              ; pos chunk suivant declare
    mov rcx,[rbp-16]
    call PngChunkPlausible
    test eax,eax
    jnz .skipchunk
    mov rax,r12
    mov rcx,[rax-40]
    add rcx,12                    ; recherche depuis les donnees
    mov r8d,0x54414449            ; "IDAT"
    call PngScanChunk
    cmp qword [r12-464],0
    jne .eof                      ; budget depasse : detail 32 pose
    cmp rax,-1
    je .skipchunk                 ; pas de recuperation : saut declare
    mov rcx,r12
    mov [rcx-40],rax
    mov rax,[rcx-32]
    mov byte [rax+INF_DETAIL],12  ; inflate (effacer un eventuel 2)
    jmp .chunkloop
.skipchunk:
    mov rax,r12
    mov rcx,[rbp-16]
    mov [rax-40],rcx
    jmp .chunkloop
.truncchunk:
    mov rax,r12
    mov rcx,[rax-40]
    add rcx,12
    mov r8d,0x54414449            ; "IDAT"
    call PngScanChunk
    cmp qword [r12-464],0
    jne .eof                      ; budget depasse : detail 32 pose
    cmp rax,-1
    je .truncfail
    mov rcx,r12
    mov [rcx-40],rax
    mov rax,[rcx-32]
    mov byte [rax+INF_DETAIL],12  ; inflate
    jmp .chunkloop
.truncfail:
    mov rax,r12
    mov rax,[rax-32]
    mov byte [rax+INF_DETAIL],2    ; chunk tronque entre IDAT
    jmp .eof
.idat:
    mov rax,r12
    mov rcx,[rax-40]
    add rcx,8
    mov [rax-40],rcx               ; debut donnees
    add rcx,[rbp-8]
    cmp rcx,[rax-16]               ; longueur IDAT bornee au fichier :
    jbe .idatendok                 ; surdeclaree = tronque a EOF, les
    mov rcx,[rax-16]               ; refills rapides ne lisent jamais
.idatendok:                        ; hors fichier (blocs vides sur le
    mov [rax-56],rcx               ; residu du buffer avant)
    sub rcx,[rax-40]
    mov [rax-48],rcx               ; reste borne
    test rcx,rcx
    jz .nextchunk               ; v27 IDAT vide : sauter CRC puis chunk suivant
                                ; (avant : chunkloop relisait le CRC comme
                                ; longueur/type -> refus raison=3)
.have:
    mov rax,r12
    mov rcx,[rax-40]
    cmp rcx,[rax-16]
    jae .eof
    mov rdx,[rax-8]
    movzx eax,byte [rdx+rcx]
    mov rcx,r12
    inc qword [rcx-40]
    dec qword [rcx-48]
    leave
    ret
.eof:
    mov rax,-1
    leave
    ret
.budget:
    mov rax,[r12-32]
    mov byte [rax+INF_DETAIL],32  ; budget transitions depasse
    mov qword [r12-464],1
    mov rax,-1
    leave
    ret

; PngBits(rcx=n) : cadre PNG, bitbuf -64, bitcnt -72 -> rax valeur ou -1
PngBits:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
.fill:
    mov rax,r12
    mov rax,[rax-72]
    cmp rax,[rbp-8]
    jae .take
    ; refill 32 bits si 4 octets IDAT contigus disponibles
    cmp rax,24
    ja .slowbyte
    mov rcx,r12
    cmp qword [rcx-48],4
    jb .slowbyte
    mov rdx,[rcx-8]
    add rdx,[rcx-40]
    mov eax,[rdx]
    mov rdx,[rcx-72]
    mov ecx,edx
    shl rax,cl
    mov rcx,r12
    or [rcx-64],rax
    add qword [rcx-72],32
    add qword [rcx-40],4
    sub qword [rcx-48],4
    jmp .fill
.slowbyte:
    call PngNextByte
    cmp rax,-1
    je .eof
    mov rcx,r12
    mov rdx,[rcx-72]
    mov ecx,edx
    shl rax,cl
    mov rcx,r12
    or [rcx-64],rax
    add qword [rcx-72],8
    jmp .fill
.take:
    mov rax,r12
    mov rax,[rax-64]
    mov ecx,[rbp-8]
    cmp ecx,64
    jae .maskdone
    mov rdx,1
    shl rdx,cl
    dec rdx
    and rax,rdx
.maskdone:
    mov [rbp-16],rax
    mov rax,r12
    mov rcx,[rbp-8]
    mov rdx,[rax-64]
    shr rdx,cl
    mov [rax-64],rdx
    mov rcx,[rbp-8]
    sub [rax-72],rcx
    mov rax,[rbp-16]
    leave
    ret
.eof:
    mov rax,r12
    mov rax,[rax-32]
    cmp byte [rax+INF_DETAIL],2
    je .eofkeep                    ; chunk tronque deja designe
    cmp byte [rax+INF_DETAIL],32
    je .eofkeep                    ; budget deja designe
    mov byte [rax+INF_DETAIL],14   ; EOF IDAT
.eofkeep:
    mov rax,-1
    leave
    ret

; PngHuffDecode(rcx=table) : cadre PNG -> rax symbole ou -1
PngHuffDecode:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    ; remplir au moins 9 bits si possible (sans echouer si fin de flux)
.fill:
    mov rax,r12
    cmp qword [rax-72],10
    jae .peek
    cmp qword [rax-72],24
    ja .slowbyte
    cmp qword [rax-48],4
    jb .slowbyte
    mov rdx,[rax-8]
    add rdx,[rax-40]
    mov edx,[rdx]
    mov rcx,[rax-72]
    shl rdx,cl
    or [rax-64],rdx
    add qword [rax-72],32
    add qword [rax-40],4
    sub qword [rax-48],4
    jmp .fill
.slowbyte:
    call PngNextByte
    cmp rax,-1
    je .peek
    mov rcx,r12
    mov rdx,[rcx-72]
    mov ecx,edx
    shl rax,cl
    mov rcx,r12
    or [rcx-64],rax
    add qword [rcx-72],8
    jmp .fill
.peek:
    mov rax,r12
    mov rax,[rax-64]
    and eax,1023
    mov rcx,[rbp-8]
    movzx edx,word [rcx+rax*2+1408]
    test edx,edx
    jz .slow
    mov eax,edx
    and edx,15
    mov [rbp-16],rdx               ; len
    shr eax,4
    mov [rbp-24],rax               ; symbole
    mov rax,r12
    mov rcx,[rbp-16]
    cmp rcx,[rax-72]
    ja .slow                       ; bits insuffisants reels : voie lente
    mov rdx,[rax-64]
    shr rdx,cl
    mov [rax-64],rdx
    sub [rax-72],rcx
    mov rax,[rbp-24]
    leave
    ret
.slow:
    mov qword [rbp-32],0           ; code
    mov qword [rbp-40],0           ; first
    mov qword [rbp-48],0           ; index
    mov qword [rbp-56],1           ; len
.slowloop:
    cmp qword [rbp-56],15
    ja .fail
    mov ecx,1
    call PngBits
    cmp rax,-1
    je .fail
    shl qword [rbp-32],1
    or [rbp-32],rax
    mov rcx,[rbp-8]
    mov rax,[rbp-56]
    mov eax,[rcx+rax*4]            ; counts[len]
    mov [rbp-64],rax
    mov rax,[rbp-32]
    sub rax,[rbp-40]
    cmp rax,[rbp-64]
    jb .found
    mov rax,[rbp-64]
    add [rbp-48],rax
    mov rax,[rbp-40]
    add rax,[rbp-64]
    shl rax,1
    mov [rbp-40],rax
    inc qword [rbp-56]
    jmp .slowloop
.found:
    mov rax,[rbp-32]
    sub rax,[rbp-40]
    add rax,[rbp-48]
    mov rcx,[rbp-8]
    movzx eax,word [rcx+rax*2+128]
    leave
    ret
.fail:
    mov rax,r12
    mov rax,[rax-32]
    cmp byte [rax+INF_DETAIL],2
    je .failkeep                   ; chunk tronque deja designe
    cmp byte [rax+INF_DETAIL],32
    je .failkeep                   ; budget deja designe
    mov byte [rax+INF_DETAIL],15 ; huffman invalide
.failkeep:
    mov rax,-1
    leave
    ret

; --- v20 : inflate en registres -------------------------------------------
; Etat chaud tenu en registres par la boucle compressee de DecodePngNative :
;   r13=bitbuf (LSB d'abord, bits au-dessus de bitcnt a zero)
;   r14=bitcnt   r15=pos dans buf   rsi=reste du chunk IDAT courant
;   rbx=curseur sortie brut   rdi=table lit (dist = rdi+4096)
; Le reste du cadre PNG (r12) ne sert qu'au refill lent (changement de
; chunk via PngNextByte, etat synchronise avant l'appel) et aux sorties.

; PngRefillReg(ecx=bits voulus, <=32 v43) -> eax 1 si bitcnt>=voulus, 0 si EOF.
; Preserve rbx, rdi, rbp, r12 ; ecrase rax, rcx, rdx, r8-r11.
; Refill rapide : 4 octets IDAT contigus d'un coup (bitcnt<voulus<=32
; a l'entree du chemin rapide, donc decalage <=31, aucun bit perdu).
PngRefillReg:
    mov r10,rcx                    ; voulus (survit a PngNextByte)
.loop:
    cmp r14,r10
    jae .ok
    cmp rsi,4
    jb .slow
    cmp r14,32
    ja .slow                       ; v45 : shift>32 perdrait des bits
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    jmp .loop
.slow:
    test rsi,rsi
    jz .nextchunk
    mov rax,[r12-8]
    movzx eax,byte [rax+r15]
    inc r15
    dec rsi
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,8
    jmp .loop
.nextchunk:
    mov [r12-40],r15
    mov [r12-48],rsi
    call PngNextByte
    mov r15,[r12-40]
    mov rsi,[r12-48]
    cmp rax,-1
    je .eof
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,8
    jmp .loop
.ok:
    mov eax,1
    ret
.eof:
    xor eax,eax
    ret

; PngHuffSlowReg(rcx=table) -> rax symbole ou -1 : decodage canonique
; bit a bit (codes >10 bits ou fin de flux), etat registres ci-dessus.
; Preserve rbx, rdi ; ecrase rax, rcx, rdx, r8-r11.
PngHuffSlowReg:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx                ; table
    mov qword [rbp-16],0           ; code
    mov qword [rbp-24],0           ; first
    mov qword [rbp-32],0           ; index
    mov qword [rbp-40],1           ; len
.loop:
    cmp qword [rbp-40],15
    ja .fail
    cmp r14,1
    jae .havebit
    mov ecx,1
    call PngRefillReg
    test eax,eax
    jz .fail
.havebit:
    mov rax,r13
    and eax,1
    shr r13,1
    dec r14
    shl qword [rbp-16],1
    or [rbp-16],rax
    mov rcx,[rbp-8]
    mov rax,[rbp-40]
    mov eax,[rcx+rax*4]            ; counts[len]
    mov [rbp-48],rax
    mov rax,[rbp-16]
    sub rax,[rbp-24]
    cmp rax,[rbp-48]
    jb .found
    mov rax,[rbp-48]
    add [rbp-32],rax
    mov rax,[rbp-24]
    add rax,[rbp-48]
    shl rax,1
    mov [rbp-24],rax
    inc qword [rbp-40]
    jmp .loop
.found:
    mov rax,[rbp-16]
    sub rax,[rbp-24]
    add rax,[rbp-32]
    mov rcx,[rbp-8]
    movzx eax,word [rcx+rax*2+128]
    leave
    ret
.fail:
    mov rax,r12
    mov rax,[rax-32]
    cmp byte [rax+INF_DETAIL],2
    je .failkeep                   ; chunk tronque deja designe
    cmp byte [rax+INF_DETAIL],32
    je .failkeep                   ; budget deja designe
    mov byte [rax+INF_DETAIL],15 ; huffman invalide
.failkeep:
    mov rax,-1
    leave
    ret

; v43 PngHuffLongReg(rcx=table) -> rax symbole ou -1 : code >10 bits
; (miss du lookahead), bitcnt>=15 garanti par l'appelant. Canonique
; en registres : code15 = reverse15(peek), boucle len 11..15 sur
; first_code/first_index. Avant : PngHuffSlowReg bit a bit avec
; locaux memoire (11-15 iterations). Preserve rbx,rdi,rsi,r15,r12-r14
; (r13/r14 consommes du code), ecrase rax,rcx,rdx,r8-r11.
PngHuffLongReg:
    mov r9,rcx                     ; table
    lea r8,[pngRev8]
    mov eax,r13d
    and eax,255
    movzx eax,byte [r8+rax]
    shl eax,7
    mov edx,r13d
    shr edx,8
    and edx,127
    movzx edx,byte [r8+rdx]
    shr edx,1
    or eax,edx                     ; code15 (bits du code en MSB)
    mov r10d,eax
    mov r8d,11                     ; len
.loop:
    cmp r8d,15
    ja .fail
    mov edx,r10d
    mov ecx,15
    sub ecx,r8d
    shr edx,cl                     ; code de longueur len
    sub edx,[r9+r8*4+768]          ; - first_code[len]
    cmp edx,[r9+r8*4]              ; < counts[len] ? (non signe)
    jb .found
    inc r8d
    jmp .loop
.found:
    add edx,[r9+r8*4+832]          ; + first_index[len]
    movzx eax,word [r9+rdx*2+128]  ; symbols[index]
    mov ecx,r8d
    shr r13,cl
    sub r14,rcx
    ret
.fail:
    mov rax,r12
    mov rax,[rax-32]
    cmp byte [rax+INF_DETAIL],2
    je .failkeep
    cmp byte [rax+INF_DETAIL],32
    je .failkeep
    mov byte [rax+INF_DETAIL],15   ; huffman invalide
.failkeep:
    mov rax,-1
    ret

section .data
pngLenBase dw 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258
pngLenExtra db 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0
pngDistBase dw 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
pngDistExtra db 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13
pngClOrder db 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
; v43 : base|extra<<16 en un dword (une charge par match)
pngLenInfo dd 3,4,5,6,7,8,9,10,65547,65549,65551,65553,131091,131095,131099,131103,196643,196651,196659,196667,262211,262227,262243,262259,327811,327843,327875,327907,258
pngDistInfo dd 1,2,3,4,65541,65543,131081,131085,196625,196633,262177,262193,327745,327777,393345,393409,459009,459137,524801,525057,590849,591361,657409,658433,724993,727041,794625,798721,868353,876545
pngPassX0 db 0,4,0,2,0,1,0
pngPassY0 db 0,0,4,0,2,0,1
pngPassDX db 8,8,4,4,2,2,1
pngPassDY db 8,8,8,4,4,2,2
align 16
pngPackLow db 0,4,8,12,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80
pngMask255 dd 255,255,255,255
pngRgbShuf db 2,1,0,0x80,5,4,3,0x80,8,7,6,0x80,11,10,9,0x80
pngAlphaOr dd 0xFF000000,0xFF000000,0xFF000000,0xFF000000
pngRgbaShuf db 2,1,0,3,6,5,4,7,10,9,8,11,14,13,12,15,2,1,0,3,6,5,4,7,10,9,8,11,14,13,12,15
pngRev4 db 0,8,4,12,2,10,6,14,1,9,5,13,3,11,7,15
; v43 : motifs dist 1..7, indices pshufb (i mod dist) et rotations
pngRev8:
    db 0,128,64,192,32,160,96,224,16,144,80,208,48,176,112,240
    db 8,136,72,200,40,168,104,232,24,152,88,216,56,184,120,248
    db 4,132,68,196,36,164,100,228,20,148,84,212,52,180,116,244
    db 12,140,76,204,44,172,108,236,28,156,92,220,60,188,124,252
    db 2,130,66,194,34,162,98,226,18,146,82,210,50,178,114,242
    db 10,138,74,202,42,170,106,234,26,154,90,218,58,186,122,250
    db 6,134,70,198,38,166,102,230,22,150,86,214,54,182,118,246
    db 14,142,78,206,46,174,110,238,30,158,94,222,62,190,126,254
    db 1,129,65,193,33,161,97,225,17,145,81,209,49,177,113,241
    db 9,137,73,201,41,169,105,233,25,153,89,217,57,185,121,249
    db 5,133,69,197,37,165,101,229,21,149,85,213,53,181,117,245
    db 13,141,77,205,45,173,109,237,29,157,93,221,61,189,125,253
    db 3,131,67,195,35,163,99,227,19,147,83,211,51,179,115,243
    db 11,139,75,203,43,171,107,235,27,155,91,219,59,187,123,251
    db 7,135,71,199,39,167,103,231,23,151,87,215,55,183,119,247
    db 15,143,79,207,47,175,111,239,31,159,95,223,63,191,127,255
; V84: repeat the last complete pixel of the 12-byte prefix block.
pngSubCarry3: db 9,10,11,9,10,11,9,10,11,9,10,11,9,10,11,9
pngSubCarry6: db 6,7,8,9,10,11,6,7,8,9,10,11,6,7,8,9
; v43 : tables defiltrage speculatif (shift bpp, shift 2bpp, a0)
pngSpecTab3:
    db 128,128,128,0,1,2,3,4,5,6,7,8,9,10,11,12
    db 128,128,128,128,128,128,0,1,2,3,4,5,6,7,8,9
    db 0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0
pngSpecTab4:
    db 128,128,128,128,0,1,2,3,4,5,6,7,8,9,10,11
    db 128,128,128,128,128,128,128,128,0,1,2,3,4,5,6,7
    db 0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3
align 16
pngPatShuf:
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1
    db 0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0
    db 0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3
    db 0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0
    db 0,1,2,3,4,5,0,1,2,3,4,5,0,1,2,3
    db 0,1,2,3,4,5,6,0,1,2,3,4,5,6,0,1
pngPatRot:
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
    db 0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1
    db 1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0
    db 0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1
    db 1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0
    db 0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1
    db 1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0
    db 0,1,0,1,0,1,0,1,0,1,0,1,0,1,0,1
    db 0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0
    db 1,2,0,1,2,0,1,2,0,1,2,0,1,2,0,1
    db 2,0,1,2,0,1,2,0,1,2,0,1,2,0,1,2
    db 0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0
    db 1,2,0,1,2,0,1,2,0,1,2,0,1,2,0,1
    db 2,0,1,2,0,1,2,0,1,2,0,1,2,0,1,2
    db 0,1,2,0,1,2,0,1,2,0,1,2,0,1,2,0
    db 0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3
    db 1,2,3,0,1,2,3,0,1,2,3,0,1,2,3,0
    db 2,3,0,1,2,3,0,1,2,3,0,1,2,3,0,1
    db 3,0,1,2,3,0,1,2,3,0,1,2,3,0,1,2
    db 0,1,2,3,0,1,2,3,0,1,2,3,0,1,2,3
    db 1,2,3,0,1,2,3,0,1,2,3,0,1,2,3,0
    db 2,3,0,1,2,3,0,1,2,3,0,1,2,3,0,1
    db 0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0
    db 1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1
    db 2,3,4,0,1,2,3,4,0,1,2,3,4,0,1,2
    db 3,4,0,1,2,3,4,0,1,2,3,4,0,1,2,3
    db 4,0,1,2,3,4,0,1,2,3,4,0,1,2,3,4
    db 0,1,2,3,4,0,1,2,3,4,0,1,2,3,4,0
    db 1,2,3,4,0,1,2,3,4,0,1,2,3,4,0,1
    db 0,1,2,3,4,5,0,1,2,3,4,5,0,1,2,3
    db 1,2,3,4,5,0,1,2,3,4,5,0,1,2,3,4
    db 2,3,4,5,0,1,2,3,4,5,0,1,2,3,4,5
    db 3,4,5,0,1,2,3,4,5,0,1,2,3,4,5,0
    db 4,5,0,1,2,3,4,5,0,1,2,3,4,5,0,1
    db 5,0,1,2,3,4,5,0,1,2,3,4,5,0,1,2
    db 0,1,2,3,4,5,0,1,2,3,4,5,0,1,2,3
    db 0,1,2,3,4,5,6,0,1,2,3,4,5,6,0,1
    db 1,2,3,4,5,6,0,1,2,3,4,5,6,0,1,2
    db 2,3,4,5,6,0,1,2,3,4,5,6,0,1,2,3
    db 3,4,5,6,0,1,2,3,4,5,6,0,1,2,3,4
    db 4,5,6,0,1,2,3,4,5,6,0,1,2,3,4,5
    db 5,6,0,1,2,3,4,5,6,0,1,2,3,4,5,6
    db 6,0,1,2,3,4,5,6,0,1,2,3,4,5,6,0
section .text

; PngMultiBuildOne(rcx=index 10 bits, r10=table multi, rdi=table lit)
; Cadre PNG rbp (slots -336 bytes, -344 leninfo, -352 total match).
; Preserve rbx,rsi,rdi,r10,r12-r15. Ecrase rax,rcx,rdx,r8,r9,r11.
PngMultiBuildOne:
    mov r11d,ecx
    xor r8d,r8d                    ; total bits
    xor r9d,r9d                    ; count litteraux
    mov dword [rbp-336],0          ; bytes accumules
.loop:
    mov eax,r11d
    mov ecx,r8d
    shr eax,cl
    and eax,1023
    movzx eax,word [rdi+rax*2+1408]
    test eax,eax
    jz .done                       ; code >10 bits : arret
    mov ecx,eax
    and ecx,15                     ; len
    lea edx,[r8+rcx]
    cmp edx,10
    ja .done
    shr eax,4                      ; symbole
    cmp eax,256
    jb .lit
    je .done                       ; EOB : repli
    cmp eax,285
    ja .done
    cmp r9d,3
    jae .done
    sub eax,257
    lea rdx,[pngLenInfo]
    mov edx,[rdx+rax*4]            ; base|extra<<16
    mov [rbp-344],edx
    mov eax,edx
    shr eax,16                     ; extra
    lea edx,[r8+rcx]
    add edx,eax
    cmp edx,10
    ja .done                       ; match+extra hors index
    mov [rbp-352],rdx              ; total nouveau
    lea ecx,[r8+rcx]               ; decalage extra
    mov eax,r11d
    shr eax,cl
    mov ecx,[rbp-344]
    shr ecx,16
    mov edx,1
    shl edx,cl
    dec edx
    and eax,edx                    ; valeur extra
    mov edx,[rbp-344]
    and edx,65535
    add eax,edx                    ; longueur match
    shl eax,7
    or eax,64
    mov edx,r9d
    shl edx,4
    or eax,edx
    or eax,[rbp-352]               ; haut de l'entree
    mov edx,eax
    mov eax,[rbp-336]              ; bas : bytes
    shl rdx,32
    or rax,rdx
    mov [r10+r11*8],rax
    ret
.lit:
    cmp r9d,3
    jae .done
    push rcx
    mov ecx,r9d
    shl ecx,3
    shl eax,cl
    or [rbp-336],eax
    pop rcx
    inc r9d
    add r8d,ecx
    cmp r8d,10
    jae .done
    jmp .loop
.done:
    mov edx,r9d
    shl edx,4
    or edx,r8d                     ; haut : total|count<<4
    mov eax,[rbp-336]
    shl rdx,32
    or rax,rdx
    mov [r10+r11*8],rax
    ret

; DecodePngNative
; Explicit entry point used only by the top-level thumbnail caller.
; Full-raster callers (SVG/MNG/ICO etc.) use DecodePngNative as before.
%define PNG_THUMB_TAG 0x504e4754
%define PNG_ST_MODE -680
%define PNG_ST_OFFSET -688
%define PNG_ST_HISTORY -696
%define PNG_ST_STRIDE -704
%define PNG_ST_CUR -712
%define PNG_ST_PREV -720
%define PNG_ST_FILL -728
%define PNG_ST_ROW -736
%define PNG_ST_OUTY -744
%define PNG_ST_NEED -752
%define PNG_ST_LIMIT -760
%define PNG_ST_CHUNK 131072
%define PNG_ST_CAP 132096
; Default stream only if the legacy raw allocation would grow the 16 MiB
; worker buffer. Small/detailed PNGs retain the contiguous path.
%ifndef PNG_ST_MIN_RAW
%define PNG_ST_MIN_RAW (16777216-PNG_RAW+1)
%endif

DecodePngThumbNative:
    mov r10d,1
    jmp DecodePngNative.entry
DecodePngNative:
    xor r10d,r10d
.entry:
    push rbp
    mov rbp,rsp
    sub rsp,832
    ; registres preserves Win64 sauves en slots libres (locaux <= -376,
    ; shadow -512..-481) : avant, push r12 etait ecrase par [rbp-8]=buf
    ; et rsi/rdi n'etaient pas sauves (appelant C corrompu au retry)
    mov [rbp-384],r12
    mov [rbp-392],rbx
    mov [rbp-400],rdi
    mov [rbp-408],rsi
    mov [rbp-416],r13
    mov [rbp-424],r14
    mov [rbp-432],r15
    mov r12,rbp
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-488],r10           ; explicit thumbnail opt-in
    mov [rbp-496],r8            ; immutable target
    mov qword [rbp+PNG_ST_MODE],0
    mov qword [rbp+PNG_ST_OFFSET],0
    mov qword [rbp+PNG_ST_LIMIT],-1 ; full-raster output never reaches this sentinel
    vmovdqu [rbp-528],xmm6
    vmovdqu [rbp-544],xmm7
    vmovdqu [rbp-560],xmm8
    vmovdqu [rbp-576],xmm9
    vmovdqu [rbp-592],xmm10
    vmovdqu [rbp-608],xmm11
    vmovdqu [rbp-624],xmm12
    vmovdqu [rbp-640],xmm13
    vmovdqu [rbp-656],xmm14
    vmovdqu [rbp-672],xmm15
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-8]               ; buf (rcx ecrase par l'appel)
    mov rdx,[rbp-16]              ; len
    mov qword [rbp-120],0
    mov qword [rbp-128],0
    mov qword [rbp-136],0
    mov qword [rbp-144],0
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov qword [rbp-88],0
    mov qword [rbp-160],0          ; taille brute (0 avant IDAT)
    mov qword [rbp-168],0          ; octets bruts produits
    mov qword [rbp-440],0          ; budget blocs inflate (pose a IDAT)
    mov qword [rbp-456],0          ; budget symboles (pose a IDAT)
    mov qword [rbp-464],0          ; drapeau budget depasse
    mov qword [rbp-472],0          ; table multi-symbole (0=off)
    mov qword [rbp-480],0          ; multi actif ce bloc
    cmp rdx,33554432               ; budget recuperation :
    ja .recbudgetcap               ; min(8*taille fichier+4 Mio, 256 Mio)
    mov rax,rdx
    shl rax,3
    add rax,4194304
    cmp rax,268435456
    jbe .recbudgetok
.recbudgetcap:
    mov rax,268435456
.recbudgetok:
    mov [rbp-448],rax
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],1   ; signature PNG
    cmp rdx,8
    jb .fail
    cmp dword [rcx],0x474E5089
    jne .fail
    cmp dword [rcx+4],0x0A1A0A0D
    jne .fail
    mov qword [rbp-40],8
    mov qword [rbp-80],0
.chunkloop:
    sub qword [rbp-448],16        ; budget : transition de chunk
    js .budgetfail
    mov rcx,[rbp-32]              ; budget central v32 (detail 33)
    mov edx,4096
    call BudgetCharge
    test eax,eax
    jz .failret
    mov rax,[rbp-32]              ; diag : pos + type du chunk courant
    mov rcx,[rbp-40]
    mov [rax+INF_DIAG0],rcx
    mov qword [rax+INF_DIAG1],0
    mov rcx,[rbp-40]
    add rcx,8
    cmp rcx,[rbp-16]
    ja .diagdone
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    mov ecx,[rcx+4]
    mov [rax+INF_DIAG1],rcx
.diagdone:
    mov rax,[rbp-40]
    add rax,8
    cmp rax,[rbp-16]
    ja .fail2                      ; chunk pre-IDAT absent/tronque
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    ; longueur BE -> [rbp-272]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    mov [rbp-272],rax
    mov eax,[rcx+4]
    cmp eax,0x54414449             ; IDAT (longueur non bornee ici :
    je .idatfound                  ;  tronque = EOF IDAT detail 14)
    cmp eax,0x444E4549             ; IEND
    je .fail3                      ; IEND avant IDAT
    ; tout autre chunk pre-IDAT doit tenir dans le fichier, sinon
    ; chunk tronque (ancillary iCCP/iTXt... declare hors fichier).
    ; v30 : recuperation par recherche d'un IHDR/IDAT intact (CRC
    ; exact) derriere le chunk tronque, sinon detail 2 conserve.
    mov rax,[rbp-40]
    add rax,12
    add rax,[rbp-272]
    cmp rax,[rbp-16]
    ja .recoverpre
    mov rcx,[rbp-8]                ; relire le type (eax ecrase)
    add rcx,[rbp-40]
    mov eax,[rcx+4]
    cmp eax,0x52444849             ; IHDR
    je .ihdr
    cmp eax,0x45544C50             ; PLTE
    je .plte
    cmp eax,0x534E5274             ; tRNS
    je .trns
    jmp .nextchunk
.ihdr:
    cmp qword [rbp-272],13
    jb .fail4                      ; IHDR court
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    add rcx,8
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    mov [rbp-80],rax
    movzx eax,byte [rcx+4]
    shl eax,8
    movzx edx,byte [rcx+5]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+6]
    or eax,edx
    shl eax,8
    movzx edx,byte [rcx+7]
    or eax,edx
    mov [rbp-88],rax
    movzx eax,byte [rcx+8]
    mov [rbp-96],rax
    movzx eax,byte [rcx+9]
    mov [rbp-104],rax
    movzx eax,byte [rcx+12]
    mov [rbp-112],rax
    ; detail contexte : profondeur<<8 | type<<16 | entrelace<<24,
    ; sous-code (octet bas) pose par chaque point d'echec distinct.
    ; srcW/H poses des IHDR : un echec pre-IDAT designe ses dimensions
    ; dans le log (avant : src=0x0, cause indistinguable).
    mov rax,[rbp-112]
    shl eax,24
    mov rcx,[rbp-104]
    shl ecx,16
    or eax,ecx
    mov rcx,[rbp-96]
    shl ecx,8
    or eax,ecx
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    mov edx,[rbp-80]
    mov [rcx+INF_SRCW],edx
    mov edx,[rbp-88]
    mov [rcx+INF_SRCH],edx
    jmp .nextchunk
.plte:
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    add rcx,8
    mov [rbp-120],rcx
    mov rax,[rbp-272]
    xor edx,edx
    mov ecx,3
    div rcx
    mov [rbp-128],rax
    jmp .nextchunk
.trns:
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    add rcx,8
    mov [rbp-136],rcx
    mov rax,[rbp-272]
    mov [rbp-144],rax
    jmp .nextchunk
.nextchunk:
    ; v30 : si l'en-tete du chunk suivant declare est implausible
    ; (longueur surestimee ayant avale l'en-tete IDAT/IHDR), chercher
    ; un chunk intact dans les donnees du chunk courant.
    mov rax,[rbp-272]
    add rax,12
    add rax,[rbp-40]
    mov [rbp-344],rax              ; pos chunk suivant declare
    mov rcx,rax
    call PngChunkPlausible
    test eax,eax
    jnz .nextok
    call .scanpre                  ; rax = candidat ou -1
    cmp qword [rbp-464],0
    jne .fail                      ; budget depasse : detail 32 pose
    cmp rax,-1
    je .nextok
    mov [rbp-40],rax
    jmp .chunkloop
.nextok:
    mov rax,[rbp-344]
    mov [rbp-40],rax
    jmp .chunkloop
.recoverpre:
    ; chunk pre-IDAT declare hors fichier : IHDR tronque mais donnees
    ; presentes (>=13 o) = le traiter, .nextchunk recuperera l'IDAT.
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    cmp dword [rcx+4],0x52444849   ; IHDR
    jne .recoverpre2
    cmp qword [rbp-272],13
    jb .recoverpre2
    mov rax,[rbp-40]
    add rax,21                     ; 8 en-tete + 13 donnees IHDR
    cmp rax,[rbp-16]
    jbe .ihdr
.recoverpre2:
    call .scanpre
    cmp qword [rbp-464],0
    jne .fail                      ; budget depasse : detail 32 pose
    cmp rax,-1
    je .fail2
    mov [rbp-40],rax
    jmp .chunkloop
.scanpre:
    ; cherche IHDR (si pas encore vu) puis IDAT intact depuis les
    ; donnees du chunk courant ; retour rax candidat ou -1.
    ; Preserve les locaux du cadre (helper sans effet de bord).
    cmp qword [rbp-80],0
    jne .scanidat
    mov rcx,[rbp-40]
    add rcx,12
    mov r8d,0x52444849             ; "IHDR"
    call PngScanChunk
    cmp rax,-1
    jne .scanret
.scanidat:
    mov rcx,[rbp-40]
    add rcx,12
    mov r8d,0x54414449             ; "IDAT"
    call PngScanChunk
.scanret:
    ret
.idatfound:
    cmp qword [rbp-80],0
    je .fail5                      ; largeur zero / IHDR absent
    cmp qword [rbp-88],0
    je .fail5                      ; hauteur zero
    cmp qword [rbp-80],65535
    ja .fail6                      ; dimension >65535 (avant 16384 :
    cmp qword [rbp-88],65535       ;  captures scroll/panoramiques
    ja .fail6                      ;  1920x20000 bloquees a tort)
    mov rax,[rbp-80]
    imul rax,[rbp-88]
    cmp rax,67108864                ; plafond 64 Mpx conserve
    ja .fail7
    cmp qword [rbp-112],1
    ja .fail8                      ; entrelace invalide
    ; canaux selon type
    mov rax,[rbp-104]
    cmp rax,0
    je .ch1
    cmp rax,2
    je .ch3
    cmp rax,3
    je .ch1
    cmp rax,4
    je .ch2
    cmp rax,6
    je .ch4
    jmp .fail9                     ; type couleur invalide
.ch1:
    mov qword [rbp-280],1
    jmp .depthchk
.ch2:
    mov qword [rbp-280],2
    jmp .depthchk
.ch3:
    mov qword [rbp-280],3
    jmp .depthchk
.ch4:
    mov qword [rbp-280],4
.depthchk:
    mov rax,[rbp-96]
    cmp rax,1
    je .depthok
    cmp rax,2
    je .depthok
    cmp rax,4
    je .depthok
    cmp rax,8
    je .depthok
    cmp rax,16
    je .depthok
    jmp .fail10                    ; profondeur invalide
.depthok:
    ; restrictions PNG : types 2/4/6 profondeur 8/16 seulement
    cmp qword [rbp-104],0
    je .bpp
    cmp qword [rbp-104],3
    je .bpp
    cmp qword [rbp-96],8
    jb .fail10                     ; profondeur <8 type 2/4/6
.bpp:
    mov rax,[rbp-280]
    imul rax,[rbp-96]
    mov [rbp-176],rax              ; bits par pixel
    add rax,7
    shr rax,3
    test rax,rax
    jnz .fbok
    mov eax,1
.fbok:
    mov [rbp-184],rax              ; octets filtre
    ; info + capacites
    mov rax,[rbp-32]
    mov edx,[rbp-80]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-88]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'P'
    ; Only strict downscale, large non-interlaced sources. Retain source
    ; dimension/legacy 512 MiB raster ceiling, output aspect and alpha policy.
    cmp qword [rbp-488],0
    je .fullout
    mov rcx,[rbp-496]
    cmp rcx,1
    jb .fullout
    cmp rcx,256
    ja .fullout
    cmp qword [rbp-112],0
    jne .fullout
    mov rdx,[rbp-80]
    imul rdx,[rbp-88]
    cmp rdx,67108864
    ja .fullout
    cmp qword [rbp-104],3
    jne .thumbtypeok
    cmp qword [rbp-96],16       ; invalid indexed depth tolerated by legacy
    je .fullout
.thumbtypeok:
    mov rdx,[rbp-80]
    cmp rdx,[rbp-88]
    cmovb rdx,[rbp-88]
    cmp rdx,128
    jbe .fullout
    lea r8,[rcx*2]
    cmp rdx,r8
    jb .fullout
    ; Same floor ratio as MakeThumb, minimum short side one pixel.
    mov r8,[rbp-80]
    mov r9,[rbp-88]
    cmp r8,r9
    jae .thumbwide
    mov rax,rcx
    imul rax,r8
    xor edx,edx
    div r9
    test eax,eax
    jnz .thumbtallok
    mov eax,1
.thumbtallok:
    mov rdx,[rbp-32]
    mov [rdx+INF_OUTW],eax
    mov [rdx+INF_OUTH],ecx
    jmp .outdims
.thumbwide:
    mov rax,rcx
    imul rax,r9
    xor edx,edx
    div r8
    test eax,eax
    jnz .thumbwideok
    mov eax,1
.thumbwideok:
    mov rdx,[rbp-32]
    mov [rdx+INF_OUTW],ecx
    mov [rdx+INF_OUTH],eax
    jmp .outdims
.fullout:
    mov qword [rbp-488],0
.outdims:
    mov rcx,[rbp-32]
    mov eax,[rcx+INF_OUTW]
    mov edx,[rcx+INF_OUTH]
    imul rax,rdx
    shl rax,2
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    ; taille brute exacte (passes)
    mov qword [rbp-160],0
    mov qword [rbp-192],0
.rawpass:
    mov rax,[rbp-112]
    test rax,rax
    jnz .rawinter
    cmp qword [rbp-192],0
    ja .rawdone
    mov rax,[rbp-80]
    mov [rbp-200],rax
    mov rax,[rbp-88]
    mov [rbp-208],rax
    jmp .rawcalc
.rawinter:
    cmp qword [rbp-192],7
    jae .rawdone
    lea rcx,[pngPassX0]
    mov rax,[rbp-192]
    movzx ecx,byte [rcx+rax]
    mov [rbp-288],rcx
    lea rcx,[pngPassDX]
    movzx ecx,byte [rcx+rax]
    mov [rbp-296],rcx
    lea rcx,[pngPassY0]
    movzx ecx,byte [rcx+rax]
    mov [rbp-304],rcx
    lea rcx,[pngPassDY]
    movzx ecx,byte [rcx+rax]
    mov [rbp-312],rcx
    mov rax,[rbp-80]
    cmp rax,[rbp-288]
    jbe .rawnext
    sub rax,[rbp-288]
    add rax,[rbp-296]
    dec rax
    xor edx,edx
    div qword [rbp-296]
    mov [rbp-200],rax
    mov rax,[rbp-88]
    cmp rax,[rbp-304]
    jbe .rawnext
    sub rax,[rbp-304]
    add rax,[rbp-312]
    dec rax
    xor edx,edx
    div qword [rbp-312]
    mov [rbp-208],rax
    jmp .rawcalc
.rawnext:
    inc qword [rbp-192]
    jmp .rawpass
.rawcalc:
    mov rax,[rbp-200]
    imul rax,[rbp-176]
    add rax,7
    shr rax,3
    inc rax
    imul rax,[rbp-208]
    add [rbp-160],rax
    inc qword [rbp-192]
    jmp .rawpass
.rawdone:
    mov rax,[rbp-160]
    add rax,PNG_RAW
    mov [rbp+PNG_ST_NEED],rax
    cmp qword [rbp-488],0
    je .workcheck
    cmp qword [rbp-160],PNG_ST_MIN_RAW
    jb .workcheck
    mov rax,[rbp-80]
    imul rax,[rbp-176]
    add rax,7
    shr rax,3
    inc rax
    mov [rbp+PNG_ST_STRIDE],rax
    lea rdx,[rax-1]
    mov [rbp-216],rdx
    ; 32K history + <=96K new filtered input with 1K token slack;
    ; two reconstructed rows, including filter byte.
    lea rax,[rax*2+PNG_RAW+PNG_ST_CAP]
    cmp rax,[rbp+PNG_ST_NEED]
    jae .workcheck
    mov [rbp+PNG_ST_NEED],rax
    mov qword [rbp+PNG_ST_MODE],1
.workcheck:
    mov rax,[rbp+PNG_ST_NEED]
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,PNG_RAW
    mov [rbp-152],rcx
    cmp qword [rbp+PNG_ST_MODE],0
    je .storageinitdone
    lea rax,[rcx+PNG_ST_CHUNK]
    mov [rbp+PNG_ST_LIMIT],rax
    lea rax,[rcx+PNG_ST_CAP]
    mov [rbp+PNG_ST_CUR],rax
    add rax,[rbp+PNG_ST_STRIDE]
    mov [rbp+PNG_ST_PREV],rax
    mov qword [rbp+PNG_ST_HISTORY],0
    mov qword [rbp+PNG_ST_FILL],0
    mov qword [rbp+PNG_ST_ROW],0
    mov qword [rbp+PNG_ST_OUTY],0
.storageinitdone:
    call PngStreamBound
    ; v45 : table multi-symbole inflate @work+16384 (8 Kio qwords,
    ; zone libre entre longueurs et brut), grandes images seulement
    ; (brut>=256 Kio) pour ne pas penaliser les petites PNG.
    cmp qword [rbp-160],262144
    jb .mtaboff
    mov rax,[rbp-32]
    mov rax,[rax+INF_WORKPTR]
    add rax,PNG_MTAB
    mov [rbp-472],rax
.mtaboff:
    ; budgets inflate : blocs <= 8192+min(brut>>12,24576),
    ; symboles <= brut+blocs+4096 (compteurs decrements)
    mov rax,[rbp-160]
    shr rax,12
    cmp rax,24576
    jbe .blkbudgetok
    mov rax,24576
.blkbudgetok:
    add rax,8192
    mov [rbp-440],rax
    add rax,[rbp-160]
    add rax,4096
    mov [rbp-456],rax
    ; position premier IDAT, longueur bornee a la fin du fichier
    mov rax,[rbp-40]
    add rax,8
    mov [rbp-40],rax
    add rax,[rbp-272]
    cmp rax,[rbp-16]
    jbe .idatclampok
    mov rax,[rbp-16]
.idatclampok:
    mov [rbp-56],rax
    sub rax,[rbp-40]
    mov [rbp-48],rax
    ; en-tete zlib
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],11   ; en-tete zlib
    mov ecx,8
    call PngBits
    cmp rax,-1
    je .fail
    and eax,15
    cmp eax,8
    jne .fail
    mov ecx,8
    call PngBits
    cmp rax,-1
    je .fail
    mov qword [rbp-168],0          ; outPos inflate
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],12   ; inflate
.blockloop:
    dec qword [rbp-440]           ; budget blocs inflate
    js .budgetfail
    mov rcx,[rbp-32]              ; budget central : HuffBuild/bloc
    mov edx,16384
    cmp qword [rbp-472],0
    je .blkcharge
    mov edx,32768                  ; + construction table multi
.blkcharge:
    call BudgetCharge
    test eax,eax
    jz .failret
    mov ecx,1
    call PngBits
    cmp rax,-1
    je .fail
    mov [rbp-320],rax              ; bfinal
    mov ecx,2
    call PngBits
    cmp rax,-1
    je .fail
    cmp rax,0
    je .stored
    cmp rax,1
    je .fixed
    cmp rax,2
    je .dynamic
    jmp .fail
.stored:
    mov rax,[rbp-72]
    and eax,7
    mov ecx,eax
    mov rax,[rbp-64]
    shr rax,cl
    mov [rbp-64],rax
    mov rax,[rbp-72]
    and eax,7
    sub [rbp-72],rax
    mov ecx,16
    call PngBits
    cmp rax,-1
    je .fail
    mov [rbp-328],rax
    mov ecx,16
    call PngBits
    cmp rax,-1
    je .fail
    xor ecx,ecx
.storedloop:
    cmp rcx,[rbp-328]
    jae .blockend
    mov [rbp-336],rcx
    cmp qword [rbp+PNG_ST_MODE],0
    je .storedspace
    cmp qword [rbp-168],PNG_ST_CHUNK
    jb .storedspace
    mov rcx,[rbp-168]
    call PngStreamFlush
    cmp rax,-1
    je .failret
    mov [rbp-168],rax
    mov rcx,[rbp-336]
.storedspace:
    ; v20 : copie en bloc quand le bitbuf est vide et que le chunk
    ; IDAT courant fournit des octets contigus (sinon octet par octet,
    ; qui traverse les chunks et vide le bitbuf).
    cmp qword [rbp-72],0
    jne .storedbyte
    cmp qword [rbp-48],0
    je .storedbyte
    mov rax,[rbp-328]
    sub rax,rcx                    ; reste a copier
    cmp rax,[rbp-48]
    jbe .storedn
    mov rax,[rbp-48]               ; limite : fin du chunk
.storedn:
    mov rcx,[rbp-168]
    add rcx,rax
    add rcx,[rbp+PNG_ST_OFFSET]
    cmp rcx,[rbp-160]
    ja .fail                       ; depasserait la taille brute exacte
    cmp qword [rbp+PNG_ST_MODE],0
    je .storedcopyok
    mov rcx,PNG_ST_CHUNK
    sub rcx,[rbp-168]              ; positive after flush
    cmp rax,rcx
    cmova rax,rcx
.storedcopyok:
    mov [rbp-344],rax
    mov rsi,[rbp-8]
    add rsi,[rbp-40]
    mov rdi,[rbp-152]
    add rdi,[rbp-168]
    mov rcx,rax
    rep movsb
    mov rax,[rbp-344]
    add [rbp-40],rax
    sub [rbp-48],rax
    add [rbp-168],rax
    add [rbp-336],rax
    mov rcx,[rbp-336]
    jmp .storedloop
.storedbyte:
    mov ecx,8
    call PngBits
    cmp rax,-1
    je .fail
    mov rcx,[rbp-168]
    mov rdx,rcx
    add rdx,[rbp+PNG_ST_OFFSET]
    cmp rdx,[rbp-160]
    jae .fail
    mov rdx,[rbp-152]
    mov [rdx+rcx],al
    inc qword [rbp-168]
    mov rcx,[rbp-336]
    inc rcx
    jmp .storedloop
.fixed:
    mov qword [rbp-328],288        ; HLIT (score multi)
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdi,[rcx+12288]
    xor r10d,r10d
.fixedloop:
    cmp r10d,288
    jae .fixeddist
    mov eax,8
    cmp r10d,144
    jb .fixedset
    mov eax,9
    cmp r10d,256
    jb .fixedset
    mov eax,7
    cmp r10d,280
    jb .fixedset
    mov eax,8
.fixedset:
    mov [rdi+r10],al
    inc r10d
    jmp .fixedloop
.fixeddist:
    xor r10d,r10d
.fixeddloop:
    cmp r10d,32
    jae .buildfixed
    mov byte [rdi+r10+288],5
    inc r10d
    jmp .fixeddloop
.buildfixed:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdx,[rcx+12288]
    add rcx,HUFF_LIT
    mov r8d,288
    call HuffBuild
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdx,[rcx+12288+288]
    add rcx,HUFF_DIST
    mov r8d,32
    call HuffBuild
    jmp .compressed
.dynamic:
    mov ecx,5
    call PngBits
    cmp rax,-1
    je .fail
    add rax,257
    mov [rbp-328],rax              ; HLIT
    mov ecx,5
    call PngBits
    cmp rax,-1
    je .fail
    inc rax
    mov [rbp-336],rax              ; HDIST
    mov ecx,4
    call PngBits
    cmp rax,-1
    je .fail
    add rax,4
    mov [rbp-344],rax              ; HCLEN
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdi,[rcx+12288+320]
    xor eax,eax
    mov ecx,19
    rep stosb
    xor r10d,r10d
.clloop:
    cmp r10,[rbp-344]
    jae .cldone
    mov [rbp-352],r10
    mov ecx,3
    call PngBits
    cmp rax,-1
    je .fail
    lea rcx,[pngClOrder]
    mov r10,[rbp-352]
    movzx ecx,byte [rcx+r10]
    mov rdx,[rbp-32]
    mov rdx,[rdx+INF_WORKPTR]
    mov [rdx+rcx+12288+320],al
    inc r10
    jmp .clloop
.cldone:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdx,[rcx+12288+320]
    add rcx,HUFF_CL
    mov r8d,19
    call HuffBuild
    ; lire HLIT+HDIST longueurs
    mov qword [rbp-352],0
.lenloop:
    mov rax,[rbp-328]
    add rax,[rbp-336]
    cmp [rbp-352],rax
    jae .lendone
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,HUFF_CL
    call PngHuffDecode
    cmp rax,-1
    je .fail
    cmp rax,16
    jb .lenone
    je .lenrep16
    cmp rax,17
    je .lenrep17
    cmp rax,18
    je .lenrep18
    jmp .fail
.lenone:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-352]
    mov [rcx+rdx+12288],al
    inc qword [rbp-352]
    jmp .lenloop
.lenrep16:
    cmp qword [rbp-352],0
    je .fail
    mov ecx,2
    call PngBits
    cmp rax,-1
    je .fail
    add rax,3
    mov [rbp-360],rax
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-352]
    movzx eax,byte [rcx+rdx+12288-1]
    mov [rbp-368],rax
    jmp .lenfill
.lenrep17:
    mov ecx,3
    call PngBits
    cmp rax,-1
    je .fail
    add rax,3
    mov [rbp-360],rax
    mov qword [rbp-368],0
    jmp .lenfill
.lenrep18:
    mov ecx,7
    call PngBits
    cmp rax,-1
    je .fail
    add rax,11
    mov [rbp-360],rax
    mov qword [rbp-368],0
.lenfill:
    xor r10d,r10d
.lenfillloop:
    cmp r10,[rbp-360]
    jae .lenloop
    mov rax,[rbp-328]
    add rax,[rbp-336]
    cmp [rbp-352],rax
    jae .fail
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-352]
    mov rax,[rbp-368]
    mov [rcx+rdx+12288],al
    inc qword [rbp-352]
    inc r10
    jmp .lenfillloop
.lendone:
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rdx,[rcx+12288]
    add rcx,HUFF_LIT
    mov r8,[rbp-328]
    call HuffBuild
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-328]
    lea rdx,[rcx+rdx+12288]
    add rcx,HUFF_DIST
    mov r8,[rbp-336]
    call HuffBuild
.compressed:
    ; v45 : construire la table multi-symbole 10 bits (1024 entrees)
    ; seulement si les codes sont courts : longueur moyenne
    ; ponderee Kraft E=sum(2^-len*len)/sum(2^-len) <= 6 bits
    ; (filtre None/photo brut : E~7,6, multi perdant mesure).
    mov qword [rbp-480],0          ; multi actif ce bloc ?
    cmp qword [rbp-472],0
    je .mtabskip
    mov rdx,[rbp-32]
    mov rdx,[rdx+INF_WORKPTR]
    add rdx,12288                  ; longueurs litlen
    xor r8,r8                      ; sumW
    xor r9,r9                      ; sumWL
    xor r11d,r11d
.mtabscore:
    cmp r11,[rbp-328]
    jae .mtabscoredone
    movzx eax,byte [rdx+r11]
    test eax,eax
    jz .mtabscorenext
    cmp eax,15
    ja .mtabscorenext
    mov ecx,15
    sub ecx,eax
    mov r10d,1
    shl r10d,cl
    add r8,r10
    imul r10,rax
    add r9,r10
.mtabscorenext:
    inc r11
    jmp .mtabscore
.mtabscoredone:
    cmp r8,32768
    jne .mtabskip                  ; code incomplet/sur-souscrit :
                                   ; index decale != peek reel, repli
    lea rax,[r8+r8*2]
    shl rax,1                      ; 6*sumW
    cmp r9,rax
    ja .mtabskip
    mov rax,[rbp-472]
    mov [rbp-480],rax
    mov r10,[rbp-472]
    mov rdi,[rbp-32]
    mov rdi,[rdi+INF_WORKPTR]      ; table lit @+0
    mov qword [rbp-360],0
.mtabbuild:
    mov rcx,[rbp-360]
    call PngMultiBuildOne
    inc qword [rbp-360]
    cmp qword [rbp-360],1024
    jb .mtabbuild
.mtabskip:
    ; v20 : boucle inflate en registres (voir PngRefillReg pour l'etat).
    ; Lookahead 10 bits inline, aucun appel par symbole dans le cas
    ; courant ; repli canonique bit a bit pour les codes >10 bits.
    push rbx
    push rsi
    push rdi
    push r13
    push r14
    push r15
    mov r13,[rbp-64]               ; bitbuf
    mov r14,[rbp-72]               ; bitcnt
    mov r15,[rbp-40]               ; pos
    mov rsi,[rbp-48]               ; reste chunk IDAT
    mov rbx,[rbp-152]
    add rbx,[rbp-168]              ; curseur sortie
    call PngStreamBound            ; physical end AND exact logical end
    mov rdi,[rbp-32]
    mov rdi,[rdi+INF_WORKPTR]
    add rdi,HUFF_LIT               ; table lit, dist a +4096
.cloop:
    cmp rbx,[rbp+PNG_ST_LIMIT]
    jb .cloopready                 ; one predicted comparison, full and stream
    mov rcx,rbx
    sub rcx,[rbp-152]
    call PngStreamFlush
    cmp rax,-1
    je .cstreamfail
    mov rbx,[rbp-152]
    add rbx,rax
.cloopready:
    ; v43/v45 : ensure 40 bits si multi actif (4 entrees <=40),
    ; sinon ensure 32 d'origine (batch 4 litteraux). Un match
    ; complet (extra<=5 + dist<=10 + extra<=13 = 28) tient aussi.
    ; Budget symboles supprime, prouve redondant (v43).
    cmp qword [rbp-480],0
    jne .cloop40
    cmp r14,32
    jae .clitpeek
    cmp rsi,4
    jb .clooprefillslow32
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    jmp .clitpeek
.clooprefillslow32:
    mov ecx,32
    call PngRefillReg
    cmp r14,32
    jae .clitpeek
    jmp .clitprudent
.cloop40:
    cmp r14,40
    jae .cmultientry
    cmp rsi,4
    jb .clooprefillslow
    cmp r14,32
    ja .clooprefill24
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    jmp .cloop
.clooprefill24:
    mov rax,[r12-8]
    mov eax,[rax+r15]
    and eax,0x00FFFFFF
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,24
    add r15,3
    sub rsi,3
    jmp .cloop
.clooprefillslow:
    mov ecx,40
    call PngRefillReg
    cmp r14,40
    jae .cmultientry
.clitprudent:
    ; fin de flux : peek prudent (bits reels <40), voie lente
    mov rax,r13
    and eax,1023
    movzx edx,word [rdi+rax*2+1408]
    test edx,edx
    jz .clitslow
    mov ecx,edx
    and ecx,15
    cmp rcx,r14
    ja .clitslow
    shr edx,4
    shr r13,cl
    sub r14,rcx
    jmp .clitdone
.clitslow:
    mov rcx,rdi
    call PngHuffSlowReg
    cmp rax,-1
    je .cfail
    mov edx,eax
    jmp .clitdone
; v45 : decode multi-symbole, table 10 bits construite par bloc.
; Entree qword : bas = bytes a stocker (byte0..2, overshoot zero),
; haut = total(4b)|count(2b)<<4|match<<6|matchlen(9b)<<7.
; Entree 0 = repli symbole unique (code long/EOB/match sans extra
; tenant dans les 10 bits). Codes lit courts (PIL/ComfyUI : 2-5
; bits dominants) => ~2,1 litteraux/entree mesures. Deroule x4 :
; ensure40 + garde rbx+16<=fin une fois pour 4 entrees.
.cmultientry:
    cmp qword [rbp-480],0
    je .clitpeek
    lea rax,[rbx+16]
    cmp rax,[rbp-376]
    ja .clitpeek
    mov r10,[rbp-480]
    mov ecx,r13d
    and ecx,1023
    mov rax,[r10+rcx*8]
    test rax,rax
    jz .cmultifallback
    mov [rbx],eax                  ; bytes, overshoot garde +16
    shr rax,32
    mov ecx,eax
    and ecx,15
    shr r13,cl
    sub r14,rcx
    shr eax,4
    mov edx,eax
    and edx,3
    add rbx,rdx
    test eax,4                     ; match (bit6>>4)
    jnz .cmultimatch
    mov ecx,r13d
    and ecx,1023
    mov rax,[r10+rcx*8]
    test rax,rax
    jz .cmultifallback
    mov [rbx],eax                  ; bytes, overshoot garde +16
    shr rax,32
    mov ecx,eax
    and ecx,15
    shr r13,cl
    sub r14,rcx
    shr eax,4
    mov edx,eax
    and edx,3
    add rbx,rdx
    test eax,4                     ; match (bit6>>4)
    jnz .cmultimatch
    mov ecx,r13d
    and ecx,1023
    mov rax,[r10+rcx*8]
    test rax,rax
    jz .cmultifallback
    mov [rbx],eax                  ; bytes, overshoot garde +16
    shr rax,32
    mov ecx,eax
    and ecx,15
    shr r13,cl
    sub r14,rcx
    shr eax,4
    mov edx,eax
    and edx,3
    add rbx,rdx
    test eax,4                     ; match (bit6>>4)
    jnz .cmultimatch
    mov ecx,r13d
    and ecx,1023
    mov rax,[r10+rcx*8]
    test rax,rax
    jz .cmultifallback
    mov [rbx],eax                  ; bytes, overshoot garde +16
    shr rax,32
    mov ecx,eax
    and ecx,15
    shr r13,cl
    sub r14,rcx
    shr eax,4
    mov edx,eax
    and edx,3
    add rbx,rdx
    test eax,4                     ; match (bit6>>4)
    jnz .cmultimatch
    jmp .cloop
.cmultifallback:
    ; entree 0 : symbole unique, ensure32 d'abord (code long
    ; 11-15 bits exige bitcnt>=15, jamais de bourrage zero)
    cmp r14,32
    jae .clitpeek
    cmp rsi,4
    jb .cmultifallbackrefill
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    jmp .clitpeek
.cmultifallbackrefill:
    mov ecx,32
    call PngRefillReg
    cmp r14,32
    jae .clitpeek
    jmp .clitprudent
.cmultimatch:
    mov r8d,eax
    shr r8d,3
    and r8d,511                    ; longueur du match
    cmp r14,32
    jae .cdistfast
    cmp rsi,4
    jb .cmultimatchrefill
    mov [rbp-336],r8
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    mov r8,[rbp-336]
    jmp .cdistfast
.cmultimatchrefill:
    mov [rbp-336],r8
    mov ecx,32
    call PngRefillReg
    mov r8,[rbp-336]
    cmp r14,32
    jae .cdistfast
    jmp .cdistpeek                 ; EOF : dist prudent, r8=len
.clitpeek:
    mov rax,r13
    and eax,1023
    movzx edx,word [rdi+rax*2+1408]
    test edx,edx
    jz .clitlong
    mov ecx,edx
    and ecx,15                     ; len<=10<=bitcnt garanti
    shr edx,4                      ; symbole
    shr r13,cl
    sub r14,rcx
    jmp .clitdone
.clitlong:
    mov rcx,rdi
    call PngHuffLongReg            ; bitcnt>=32>=15
    cmp rax,-1
    je .cfail
    mov edx,eax
.clitdone:
    cmp edx,256
    jb .cliteral
    je .cblockend
    cmp edx,285
    ja .cfail
    ; match : ensure32 couvre extra+dist+extra (28 bits max)
    cmp r14,32
    jae .cmatchfast
    cmp rsi,4
    jb .cmatchrefill
    mov [rbp-336],rdx
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    mov rdx,[rbp-336]
    jmp .cmatchfast
.cmatchrefill:
    mov [rbp-336],rdx
    mov ecx,32
    call PngRefillReg
    mov rdx,[rbp-336]
    cmp r14,32
    jae .cmatchfast
    mov rax,rdx
    jmp .cmatchslow                ; EOF : ancien chemin prudent
.cmatchfast:
    sub edx,257
    lea rcx,[pngLenInfo]
    mov r8d,[rcx+rdx*4]            ; base|extra<<16
    mov ecx,r8d
    shr ecx,16
    and r8d,65535
    bzhi rdx,r13,rcx               ; extra bits (0 si extra=0, BMI2)
    add r8,rdx
    shr r13,cl
    sub r14,rcx
.cdistfast:                        ; r8=len, bitcnt>=32 (dist+extra<=23)
    mov rax,r13
    and eax,1023
    lea rcx,[rdi+4096]
    movzx edx,word [rcx+rax*2+1408]
    test edx,edx
    jz .cdistlong
    mov ecx,edx
    and ecx,15
    shr edx,4
    shr r13,cl
    sub r14,rcx
    jmp .cdistfastdone
.cdistlong:
    mov [rbp-336],r8
    lea rcx,[rdi+4096]
    call PngHuffLongReg            ; bitcnt>=27>=15
    mov r8,[rbp-336]
    cmp rax,-1
    je .cfail
    mov edx,eax
.cdistfastdone:
    cmp edx,29
    ja .cfail
    lea rcx,[pngDistInfo]
    mov r9d,[rcx+rdx*4]
    mov ecx,r9d
    shr ecx,16
    and r9d,65535
    bzhi rdx,r13,rcx
    add r9,rdx
    shr r13,cl
    sub r14,rcx
    jmp .cdistok
.cmatchslow:
    sub rax,257
    lea rcx,[pngLenBase]
    movzx r8d,word [rcx+rax*2]     ; longueur de base
    lea rcx,[pngLenExtra]
    movzx ecx,byte [rcx+rax]       ; bits supplementaires
    test ecx,ecx
    jz .clenok
    cmp r14,rcx
    jae .clenextra
    mov [rbp-336],r8
    mov [rbp-344],rcx
    call PngRefillReg              ; ecx = bits voulus
    test eax,eax
    jz .cfail
    mov r8,[rbp-336]
    mov rcx,[rbp-344]
.clenextra:
    mov edx,1
    shl rdx,cl
    dec rdx
    and rdx,r13
    add r8,rdx                     ; longueur totale
    shr r13,cl
    sub r14,rcx
.clenok:
    cmp r14,15
    jae .cdistpeek
    cmp rsi,4
    jb .cdistrefillslow
    mov rax,[r12-8]
    mov eax,[rax+r15]
    mov ecx,r14d
    shl rax,cl
    or r13,rax
    add r14,32
    add r15,4
    sub rsi,4
    jmp .cdistpeek
.cdistrefillslow:
    mov [rbp-336],r8
    mov ecx,15
    call PngRefillReg
    mov r8,[rbp-336]
.cdistpeek:
    mov rax,r13
    and eax,1023
    lea rcx,[rdi+4096]
    movzx edx,word [rcx+rax*2+1408]
    test edx,edx
    jz .cdistslow
    mov ecx,edx
    and ecx,15
    cmp rcx,r14
    ja .cdistslow
    shr edx,4
    shr r13,cl
    sub r14,rcx
    mov eax,edx
    jmp .cdistdone
.cdistslow:
    mov [rbp-336],r8
    lea rcx,[rdi+4096]
    call PngHuffSlowReg
    mov r8,[rbp-336]
    cmp rax,-1
    je .cfail
.cdistdone:
    cmp rax,29
    ja .cfail
    lea rcx,[pngDistBase]
    movzx r9d,word [rcx+rax*2]     ; distance de base
    lea rcx,[pngDistExtra]
    movzx ecx,byte [rcx+rax]
    test ecx,ecx
    jz .cdistok
    cmp r14,rcx
    jae .cdistextra
    mov [rbp-336],r8
    mov [rbp-344],r9
    mov [rbp-352],rcx
    call PngRefillReg
    test eax,eax
    jz .cfail
    mov r8,[rbp-336]
    mov r9,[rbp-344]
    mov rcx,[rbp-352]
.cdistextra:
    mov edx,1
    shl rdx,cl
    dec rdx
    and rdx,r13
    add r9,rdx                     ; distance totale
    shr r13,cl
    sub r14,rcx
.cdistok:
    mov rax,rbx
    sub rax,[rbp-152]              ; outPos
    cmp r9,rax
    ja .cfail                      ; distance avant le debut
    mov rax,[rbp-376]
    sub rax,rbx
    cmp r8,rax
    ja .cfail                      ; depasse la taille brute exacte
    mov r10,rbx
    sub r10,r9                     ; source du match
    ; v43 : copie large. Avant : cascade 32/16/8/4/1 + vzeroupper,
    ; les matchs photo dominants (len 6/7, dist>=32) tombaient en
    ; boucle octet par octet. Overshoot (ecriture au-dela de len,
    ; reecrite par les symboles suivants) seulement si garde par la
    ; fin brute exacte [rbp-376] : jamais hors allocation.
    cmp r8,16
    ja .ccopybig
    cmp r9,8
    jb .ccopypat16
    ; dist>=8, len<=16 : 1-2 qwords sequentiels (2e charge a
    ; dst+8-dist, deja ecrit/original car dist>=8)
    lea rax,[rbx+16]
    cmp rax,[rbp-376]
    ja .ccopy1                     ; pres de la fin brute : exact
    mov rax,[r10]
    mov [rbx],rax
    cmp r8,8
    jbe .ccopyfinish
    mov rax,[r10+8]
    mov [rbx+8],rax
    jmp .ccopyfinish
.ccopypat16:
    ; dist 1..7, len<=16 : motif periodique en un pshufb+store xmm
    lea rax,[rbx+16]
    cmp rax,[rbp-376]
    ja .ccopy1
    vmovdqu xmm0,[r10]
    lea rax,[pngPatShuf]
    mov rcx,r9
    dec rcx
    shl rcx,4
    vpshufb xmm0,xmm0,[rax+rcx]
    vmovdqu [rbx],xmm0
    jmp .ccopyfinish
.ccopybig:
    cmp r9,32
    jae .ccopy32
    cmp r9,16
    jae .ccopy16
    cmp r9,8
    jae .ccopy8
    ; dist 1..7, len>16 : motif xmm tourne de (16 mod dist) par pas
    vmovdqu xmm0,[r10]
    lea rax,[pngPatShuf]
    mov rcx,r9
    dec rcx
    shl rcx,4
    vpshufb xmm0,xmm0,[rax+rcx]    ; motif phase 0
    mov eax,16
    xor edx,edx
    div r9
    mov r11,rdx                    ; pas de phase = 16 mod dist
    xor ecx,ecx                    ; phase courante
.ccopypatloop:
    cmp r8,16
    jbe .ccopypattail
    lea rax,[pngPatRot]
    mov rdx,r9
    dec rdx
    imul rdx,7
    add rdx,rcx
    shl rdx,4
    vpshufb xmm1,xmm0,[rax+rdx]
    vmovdqu [rbx],xmm1
    add rbx,16
    sub r8,16
    add rcx,r11
    cmp rcx,r9
    jb .ccopypatloop
    sub rcx,r9
    jmp .ccopypatloop
.ccopypattail:
    mov r10,rbx
    sub r10,r9
    jmp .ccopy1                    ; queue <=16 octets exacte
.ccopy32:
    cmp r8,32
    jb .ccopytail                  ; dist>=32 > reste : sans chevauchement
    vmovdqu ymm0,[r10]
    vmovdqu [rbx],ymm0
    add r10,32
    add rbx,32
    sub r8,32
    jmp .ccopy32
.ccopy16:
    cmp r8,16
    jb .ccopytail                  ; dist>=16 > reste
    vmovdqu xmm0,[r10]
    vmovdqu [rbx],xmm0
    add r10,16
    add rbx,16
    sub r8,16
    jmp .ccopy16
.ccopy8:
    cmp r8,8
    jb .ccopytail                  ; dist>=8 > reste
    mov rax,[r10]
    mov [rbx],rax
    add r10,8
    add rbx,8
    sub r8,8
    jmp .ccopy8
.ccopytail:
    ; reste r8<=32, dist>=r8 (source entierement avant dst) :
    ; deux charges puis deux stores qui se recouvrent, exacts.
    test r8,r8
    jz .cloop
    cmp r8,16
    ja .ccopytail32
    cmp r8,8
    ja .ccopytail16
    cmp r8,4
    jb .ccopy1
    mov eax,[r10]
    mov ecx,[r10+r8-4]
    mov [rbx],eax
    mov [rbx+r8-4],ecx
    jmp .ccopyfinish
.ccopytail16:
    mov rax,[r10]
    mov rcx,[r10+r8-8]
    mov [rbx],rax
    mov [rbx+r8-8],rcx
    jmp .ccopyfinish
.ccopytail32:
    vmovdqu xmm0,[r10]
    vmovdqu xmm1,[r10+r8-16]
    vmovdqu [rbx],xmm0
    vmovdqu [rbx+r8-16],xmm1
.ccopyfinish:
    add rbx,r8
    jmp .cloop
.ccopy1:
    test r8,r8
    jz .cloop
    mov al,[r10]
    mov [rbx],al
    inc r10
    inc rbx
    dec r8
    jmp .ccopy1
.cliteral:
    lea rax,[rbx+4]
    cmp rax,[rbp-376]
    ja .clitsingle                 ; moins de 4 octets de marge brute
    mov [rbx],dl
    inc rbx
    ; v43 : batch jusqu'a 3 litteraux de plus sans ensure32
    ; (bitcnt>=10 controle par pas, len<=10 garanti par le peek)
    cmp r14,10
    jb .cloop
    mov rax,r13
    and eax,1023
    movzx edx,word [rdi+rax*2+1408]
    test edx,edx
    jz .cloop                      ; code long : ensure32 + canonique
    mov ecx,edx
    and ecx,15
    shr edx,4
    shr r13,cl
    sub r14,rcx
    cmp edx,256
    jae .clitdone                  ; match/EOB/invalide
    mov [rbx],dl
    inc rbx
    cmp r14,10
    jb .cloop
    mov rax,r13
    and eax,1023
    movzx edx,word [rdi+rax*2+1408]
    test edx,edx
    jz .cloop                      ; code long : ensure32 + canonique
    mov ecx,edx
    and ecx,15
    shr edx,4
    shr r13,cl
    sub r14,rcx
    cmp edx,256
    jae .clitdone                  ; match/EOB/invalide
    mov [rbx],dl
    inc rbx
    cmp r14,10
    jb .cloop
    mov rax,r13
    and eax,1023
    movzx edx,word [rdi+rax*2+1408]
    test edx,edx
    jz .cloop                      ; code long : ensure32 + canonique
    mov ecx,edx
    and ecx,15
    shr edx,4
    shr r13,cl
    sub r14,rcx
    cmp edx,256
    jae .clitdone                  ; match/EOB/invalide
    mov [rbx],dl
    inc rbx
    jmp .cloop
.clitsingle:
    cmp rbx,[rbp-376]
    jae .cfail
    mov [rbx],dl
    inc rbx
    jmp .cloop
.cblockend:
    mov [rbp-64],r13
    mov [rbp-72],r14
    mov [rbp-40],r15
    mov [rbp-48],rsi
    mov rax,rbx
    sub rax,[rbp-152]
    mov [rbp-168],rax
    pop r15
    pop r14
    pop r13
    pop rdi
    pop rsi
    pop rbx
    jmp .blockend
.cstreamfail:
    pop r15
    pop r14
    pop r13
    pop rdi
    pop rsi
    pop rbx
    jmp .failret
.cfail:
    mov [rbp-64],r13
    mov [rbp-72],r14
    mov [rbp-40],r15
    mov [rbp-48],rsi
    mov rax,rbx
    sub rax,[rbp-152]
    mov [rbp-168],rax
    pop r15
    pop r14
    pop r13
    pop rdi
    pop rsi
    pop rbx
    jmp .fail
.blockend:
    ; v30 : donnees brutes completes = image complete, meme sans
    ; bloc final (sync-flush seul, Adler/IEND/ancillary tronque
    ; apres IDAT : captures du log v29 detail 0x00060802).
    mov rax,[rbp-168]
    add rax,[rbp+PNG_ST_OFFSET]
    cmp rax,[rbp-160]
    je .rawcomplete
    cmp qword [rbp-320],0
    je .blockloop
    jmp .fail
.outsmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],16   ; outCap insuffisant
    mov eax,2
    jmp .ret
.worksmall:
    mov rcx,[rbp-32]
    mov byte [rcx+INF_DETAIL],17   ; workCap insuffisant
    mov rax,[rbp+PNG_ST_NEED]
    mov [rcx+INF_WORKNEED],rax
    mov eax,3
    jmp .ret
.fail2:
    cmp qword [rbp-464],0
    jne .failret                   ; budget deja designe (detail 32)
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],2
    jmp .fail
.fail3:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],3
    jmp .fail
.fail4:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],4
    jmp .fail
.fail5:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],5
    jmp .fail
.fail6:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],6
    jmp .fail
.fail7:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],7
    jmp .fail
.fail8:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],8
    jmp .fail
.fail9:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],9
    jmp .fail
.fail10:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],10
    jmp .fail
.budgetfail:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],32  ; budget depasse (blocs/transitions)
    mov qword [rbp-464],1
    jmp .failret
.fail:
    cmp qword [rbp-464],0
    jne .failret                   ; budget : jamais de tolerance
    ; v30 : echec inflate/EOF/chunk tronque apres production brute
    ; complete (EOB/bloc final manquant) = defiltrer quand meme.
    cmp qword [rbp-160],0
    je .failret
    mov rax,[rbp-168]
    add rax,[rbp+PNG_ST_OFFSET]
    cmp rax,[rbp-160]
    je .rawcomplete
    jmp .failret
.rawcomplete:
    cmp qword [rbp+PNG_ST_MODE],0
    je PngUnfilter
    mov rcx,[rbp-168]
    call PngStreamFlush
    cmp rax,-1
    je .failret
    mov rax,[rbp+PNG_ST_ROW]
    cmp rax,[rbp-88]
    jne .failret
    cmp qword [rbp+PNG_ST_FILL],0
    jne .failret
    mov rcx,[rbp-32]
    mov eax,[rcx+INF_OUTH]
    cmp rax,[rbp+PNG_ST_OUTY]
    jne .failret
    mov byte [rcx+INF_DETAIL],13
    ; Match historical terminal noninterlaced rowloop charge.
    mov rdx,[rbp+PNG_ST_STRIDE]
    dec rdx
    shr rdx,4
    add rdx,256
    call BudgetCharge
    test eax,eax
    jz .failret
    mov dword [rcx+INF_DIAG1],PNG_THUMB_TAG
    mov eax,1
    jmp .ret
.failret:
    xor eax,eax
.ret:
    vmovdqu xmm6,[rbp-528]
    vmovdqu xmm7,[rbp-544]
    vmovdqu xmm8,[rbp-560]
    vmovdqu xmm9,[rbp-576]
    vmovdqu xmm10,[rbp-592]
    vmovdqu xmm11,[rbp-608]
    vmovdqu xmm12,[rbp-624]
    vmovdqu xmm13,[rbp-640]
    vmovdqu xmm14,[rbp-656]
    vmovdqu xmm15,[rbp-672]
    vzeroupper                     ; v43 : une fois, pas par match
    mov r12,[rbp-384]
    mov rbx,[rbp-392]
    mov rdi,[rbp-400]
    mov rsi,[rbp-408]
    mov r13,[rbp-416]
    mov r14,[rbp-424]
    mov r15,[rbp-432]
    leave
    ret

; Suite DecodePngNative : defiltrage + conversion BGRA (meme cadre)
PngUnfilter:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],13   ; defiltrage (filtre >4 = echec)
    mov qword [rbp-240],0          ; curseur brut
    mov qword [rbp-192],0          ; passe
.passloop:
    cmp qword [rbp-112],0
    jne .inter
    cmp qword [rbp-192],0
    ja .alldone
    mov qword [rbp-288],0
    mov qword [rbp-304],0
    mov qword [rbp-296],1
    mov qword [rbp-312],1
    mov rax,[rbp-80]
    mov [rbp-200],rax
    mov rax,[rbp-88]
    mov [rbp-208],rax
    jmp .passok
.inter:
    cmp qword [rbp-192],7
    jae .alldone
    lea rcx,[pngPassX0]
    mov rax,[rbp-192]
    movzx ecx,byte [rcx+rax]
    mov [rbp-288],rcx
    lea rcx,[pngPassDX]
    movzx ecx,byte [rcx+rax]
    mov [rbp-296],rcx
    lea rcx,[pngPassY0]
    movzx ecx,byte [rcx+rax]
    mov [rbp-304],rcx
    lea rcx,[pngPassDY]
    movzx ecx,byte [rcx+rax]
    mov [rbp-312],rcx
    mov rax,[rbp-80]
    cmp rax,[rbp-288]
    jbe .nextpass
    sub rax,[rbp-288]
    add rax,[rbp-296]
    dec rax
    xor edx,edx
    div qword [rbp-296]
    mov [rbp-200],rax
    mov rax,[rbp-88]
    cmp rax,[rbp-304]
    jbe .nextpass
    sub rax,[rbp-304]
    add rax,[rbp-312]
    dec rax
    xor edx,edx
    div qword [rbp-312]
    mov [rbp-208],rax
.passok:
    mov rax,[rbp-200]
    imul rax,[rbp-176]
    add rax,7
    shr rax,3
    mov [rbp-216],rax              ; octets par ligne passe
    mov qword [rbp-224],0          ; ligne precedente
    mov qword [rbp-248],0          ; y passe
.rowloop:
    mov rcx,[rbp-32]              ; budget central defiltrage/conversion
    mov rdx,[rbp-216]
    shr rdx,4
    add rdx,256
    call BudgetCharge
    test eax,eax
    jz .fail2
    mov rax,[rbp-248]
    cmp rax,[rbp-208]
    jae .nextpass
    mov rax,[rbp-152]
    add rax,[rbp-240]
    movzx eax,byte [rax]
    mov [rbp-320],rax              ; filtre
    cmp rax,4
    ja .fail2
    mov rax,[rbp-152]
    add rax,[rbp-240]
    inc rax
    mov [rbp-232],rax              ; ligne courante
    mov rcx,[rbp-232]
    mov rdx,[rbp-224]
    mov r8,[rbp-216]
    mov r9,[rbp-184]
    mov eax,[rbp-320]
    call PngUnfilterRow
.unfdone:
    cmp qword [rbp-488],0
    jne .rowdone              ; raw defiltered, skip complete BGRA raster
    ; v34 proto : conversion rapide non entrelacee, profondeur 8, RGB/RGBA
    cmp qword [rbp-112],0
    jne .pxsetup
    cmp qword [rbp-96],8
    jne .pxsetup
    cmp qword [rbp-104],2
    jne .convcheckrgba
    cmp qword [rbp-144],6
    jae .pxsetup
    jmp .convfast
.convcheckrgba:
    cmp qword [rbp-104],6
    jne .pxsetup
.convfast:
    mov rax,[rbp-248]              ; y
    imul rax,[rbp-80]              ; y*W
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_OUTPTR]
    lea r9,[rcx+rax*4]             ; dst ligne
    mov r8,[rbp-232]               ; src ligne defiltree
    xor ecx,ecx                    ; x
    cmp qword [rbp-104],6
    je .convrgbaloop
    cmp qword [rbp-80],6
    jb .convtail
    mov r10,[rbp-80]
    sub r10,5                      ; boucle 4px tant que x < W-5 (load 16 o dans la ligne)
.convrgloop:
    cmp rcx,r10
    jae .convtail
    vmovdqu xmm0,[r8]
    vpshufb xmm0,xmm0,[pngRgbShuf]
    vpor xmm0,xmm0,[pngAlphaOr]
    vmovdqu [r9],xmm0
    add r8,12
    add r9,16
    add rcx,4
    jmp .convrgloop
.convrgbaloop:
    cmp qword [rbp-80],8
    jb .convtail
    mov rax,[rbp-80]
    sub rax,7
    cmp rcx,rax
    jae .convtail
    vmovdqu ymm0,[r8]
    vpshufb ymm0,ymm0,[pngRgbaShuf]
    vmovdqu [r9],ymm0
    add r8,32
    add r9,32
    add rcx,8
    jmp .convrgbaloop
.convtail:
    vzeroupper
    mov [rbp-256],rcx
    jmp .pxloop
.pxsetup:
    ; convertir les pixels de la ligne
    mov qword [rbp-256],0          ; x passe
.pxloop:
    mov rax,[rbp-256]
    cmp rax,[rbp-200]
    jae .rowdone
    ; destination
    mov rax,[rbp-248]
    imul rax,[rbp-312]
    add rax,[rbp-304]              ; srcY
    imul rax,[rbp-80]
    mov rcx,[rbp-256]
    imul rcx,[rbp-296]
    add rcx,[rbp-288]              ; srcX
    add rax,rcx
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_OUTPTR]
    lea rcx,[rcx+rax*4]
    mov [rbp-360],rcx              ; dst
    mov byte [rcx+3],0xFF
    mov rax,[rbp-104]
    cmp rax,0
    jne .pxcheckrgb
    cmp qword [rbp-144],2
    jae .pxtrns
    jmp .pxnormal
.pxcheckrgb:
    cmp rax,2
    jne .pxnormal
    cmp qword [rbp-144],6
    jae .pxtrns
.pxnormal:
    cmp rax,6
    je .pxrgba
    cmp rax,2
    je .pxrgb
    cmp rax,3
    je .pxpal
    cmp rax,4
    je .pxgraya
    ; type 0 gris
    call PngSample
    mov rcx,[rbp-360]
    mov [rcx],al
    mov [rcx+1],al
    mov [rcx+2],al
    jmp .pxnext
.pxtrns:
    mov rcx,[rbp-232]
    mov edx,[rbp-256]
    call PngThumbSample
    mov rcx,[rbp-360]
    mov [rcx],eax
    jmp .pxnext
.pxgraya:
    cmp qword [rbp-96],16
    je .pxgraya16
    mov rax,[rbp-256]
    shl rax,1
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+1]
    mov rcx,[rbp-360]
    mov [rcx],dl
    mov [rcx+1],dl
    mov [rcx+2],dl
    mov [rcx+3],r8b
    jmp .pxnext
.pxgraya16:
    mov rax,[rbp-256]
    shl rax,2
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+2]
    mov rcx,[rbp-360]
    mov [rcx],dl
    mov [rcx+1],dl
    mov [rcx+2],dl
    mov [rcx+3],r8b
    jmp .pxnext
.pxpal:
    call PngSampleRaw
    mov [rbp-368],rax
    cmp rax,[rbp-128]
    jae .pxblack
    lea rax,[rax*2+rax]
    add rax,[rbp-120]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+1]
    movzx r9d,byte [rax+2]
    mov rcx,[rbp-360]
    mov [rcx],r9b
    mov [rcx+1],r8b
    mov [rcx+2],dl
    mov rax,[rbp-368]
    cmp rax,[rbp-144]
    jae .pxnext
    add rax,[rbp-136]
    movzx eax,byte [rax]
    mov rcx,[rbp-360]
    mov [rcx+3],al
    jmp .pxnext
.pxblack:
    mov rcx,[rbp-360]
    mov dword [rcx],0xFF000000
    jmp .pxnext
.pxrgb:
    cmp qword [rbp-96],16
    je .pxrgb16
    mov rax,[rbp-256]
    lea rax,[rax*2+rax]
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+1]
    movzx r9d,byte [rax+2]
    mov rcx,[rbp-360]
    mov [rcx],r9b
    mov [rcx+1],r8b
    mov [rcx+2],dl
    jmp .pxnext
.pxrgb16:
    mov rax,[rbp-256]
    lea rax,[rax*2+rax]
    shl rax,1
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+2]
    movzx r9d,byte [rax+4]
    mov rcx,[rbp-360]
    mov [rcx],r9b
    mov [rcx+1],r8b
    mov [rcx+2],dl
    jmp .pxnext
.pxrgba:
    cmp qword [rbp-96],16
    je .pxrgba16
    mov rax,[rbp-256]
    shl rax,2
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+1]
    movzx r9d,byte [rax+2]
    movzx r10d,byte [rax+3]
    mov rcx,[rbp-360]
    mov [rcx],r9b
    mov [rcx+1],r8b
    mov [rcx+2],dl
    mov [rcx+3],r10b
    jmp .pxnext
.pxrgba16:
    mov rax,[rbp-256]
    shl rax,3
    add rax,[rbp-232]
    movzx edx,byte [rax]
    movzx r8d,byte [rax+2]
    movzx r9d,byte [rax+4]
    movzx r10d,byte [rax+6]
    mov rcx,[rbp-360]
    mov [rcx],r9b
    mov [rcx+1],r8b
    mov [rcx+2],dl
    mov [rcx+3],r10b
.pxnext:
    inc qword [rbp-256]
    jmp .pxloop
.rowdone:
    mov rax,[rbp-232]
    mov [rbp-224],rax
    mov rax,[rbp-216]
    inc rax
    add [rbp-240],rax
    inc qword [rbp-248]
    jmp .rowloop
.nextpass:
    inc qword [rbp-192]
    jmp .passloop
.alldone:
    cmp qword [rbp-488],0
    je .fullsuccess
    call PngThumbRender
    jmp DecodePngNative.ret
.fullsuccess:
    mov eax,1
    jmp DecodePngNative.ret
.fail2:
    xor eax,eax
    jmp DecodePngNative.ret

; PngSampleRaw : cadre PNG (rbp chaine via [rbp] car appel direct)
; -> rax echantillon brut du pixel [rbp-256] ligne [rbp-232], profondeur [rbp-96]
PngSampleRaw:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov rax,r12
    mov rcx,[rax-96]
    cmp rcx,8
    je .d8
    cmp rcx,16
    je .d16
    ; profondeurs 1/2/4 emballees
    mov rax,r12
    mov rcx,[rax-96]
    mov rax,[rax-256]
    imul rax,rcx                   ; position bit
    mov [rbp-8],rax
    shr rax,3
    mov rcx,r12
    add rax,[rcx-232]
    movzx eax,byte [rax]
    mov [rbp-16],rax
    mov rax,[rbp-8]
    and eax,7
    mov rcx,r12
    mov rcx,[rcx-96]
    mov edx,8
    sub rdx,rcx
    sub rdx,rax                    ; decalage
    mov ecx,edx
    mov rax,[rbp-16]
    shr rax,cl
    mov rcx,r12
    mov ecx,[rcx-96]
    mov edx,1
    shl rdx,cl
    dec rdx
    and rax,rdx
    leave
    ret
.d8:
    mov rax,r12
    mov rcx,[rax-256]
    add rcx,[rax-232]
    movzx eax,byte [rcx]
    leave
    ret
.d16:
    mov rax,r12
    mov rcx,[rax-256]
    shl rcx,1
    add rcx,[rax-232]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    leave
    ret

; PngSample : gris mis a l'echelle 0..255
PngSample:
    push rbp
    mov rbp,rsp
    sub rsp,64
    call PngSampleRaw
    mov [rbp-16],rax
    mov rax,r12
    mov rcx,[rax-96]
    cmp rcx,8
    je .done
    cmp rcx,16
    je .d16
    cmp rcx,1
    je .d1
    cmp rcx,2
    je .d2
    mov rax,[rbp-16]
    imul rax,17
    leave
    ret
.d1:
    mov rax,[rbp-16]
    imul rax,255
    leave
    ret
.d2:
    mov rax,[rbp-16]
    imul rax,85
    leave
    ret
.d16:
    mov rax,[rbp-16]
    shr rax,8
    leave
    ret
.done:
    mov rax,[rbp-16]
    leave
    ret

; Exact historical MakeThumb bilinear on raw reconstructed PNG scanlines.
; The fast entry point never changes the legacy full raster decode.
; Parent PNG frame is r12. All source scanlines were inflated and
; defiltered successfully before this routine, with all original budgets.
; It preserves semantic PNG alpha and valid tRNS color keys.
;
; ThumbAlphaMix4(rcx=four packed BGRA/RGBA pixels TL,BL,TR,BR,
; edx=fx 0..255, r8d=fy 0..255) -> raw straight colour.
; One exact 2D interpolation in premultiplied space for mixed alpha;
; opaque caller path retains legacy two-pass rounded colour exactly.
ThumbAlphaMix4:
    sub rsp,80
    mov [rsp+32],rcx
    mov eax,256
    sub eax,edx
    mov r9d,256
    sub r9d,r8d
    mov r10d,eax
    imul r10d,r9d
    mov [rsp],r10d
    imul eax,r8d
    mov [rsp+4],eax
    imul r9d,edx
    mov [rsp+8],r9d
    imul edx,r8d
    mov [rsp+12],edx
    vpxor xmm4,xmm4,xmm4
    xor r9d,r9d
    xor r10d,r10d
.loop:
    mov rcx,[rsp+32]
    mov eax,[rcx+r10*4]
    shr eax,24
    imul eax,[rsp+r10*4]       ; alpha weighted <= 255*65536
    add r9d,eax
    vmovd xmm1,eax
    vpbroadcastd xmm1,xmm1
    vpmovzxbd xmm0,[rcx+r10*4] ; exact four bytes
    vpmulld xmm0,xmm0,xmm1
    vpaddd xmm4,xmm4,xmm0     ; unsigned sum <= 255*255*65536
    inc r10d
    cmp r10d,4
    jb .loop
    mov eax,r9d
    add eax,32768
    shr eax,16
    test eax,eax
    jz .zero
    shl eax,24
    mov r10d,eax
    vmovdqu [rsp+16],xmm4
    mov r8d,r9d
    shr r8d,1
    xor r11d,r11d
.color:
    mov eax,[rsp+16+r11*4]
    add eax,r8d
    xor edx,edx
    div r9d
    mov ecx,r11d
    shl ecx,3
    shl eax,cl
    or r10d,eax
    inc r11d
    cmp r11d,3
    jb .color
    mov eax,r10d
    add rsp,80
    ret
.zero:
    xor eax,eax
    add rsp,80
    ret

; PngThumbAxis(ecx=destination index, edx=source dimension, r8d=dest dimension)
; eax source0, edx source1, r8d fractional weight (0..255)
PngThumbAxis:
    mov eax,ecx
    lea rax,[rax*2+1]
    mov r9d,edx
    imul rax,r9
    shl rax,7
    xor edx,edx
    div r8
    sub rax,128
    jns .pos
    xor eax,eax
.pos:
    lea rdx,[r9-1]
    shl rdx,8
    cmp rax,rdx
    cmova rax,rdx
    mov r8d,eax
    and r8d,255
    shr rax,8
    lea edx,[eax+1]
    cmp edx,r9d
    jb .done
    mov edx,eax
.done:
    ret

; PngThumbSample(rcx=raw row, edx=x, r12=PNG frame) -> BGRA dword.
; Preserve explicit alpha, tRNS palette and color-key transparency.
; Match all existing conversion paths, including 16-bit high byte,
; grayscale levels and out-of-range palette fallback black.
PngThumbSample:
    mov r8d,[r12-104]            ; colour type
    mov r9d,[r12-96]             ; depth
    cmp r8d,2
    je .rgb
    cmp r8d,6
    je .rgba
    cmp r8d,4
    je .graya
    ; packed/indexed or grayscale
    cmp r9d,8
    je .byte
    cmp r9d,16
    je .widegray
    mov eax,edx
    imul eax,r9d
    mov r10d,eax
    shr eax,3
    movzx eax,byte [rcx+rax]
    and r10d,7
    mov ecx,8
    sub ecx,r9d
    sub ecx,r10d
    shr eax,cl
    mov r10d,1
    mov ecx,r9d
    shl r10d,cl
    dec r10d
    and eax,r10d
    jmp .grayorpal
.byte:
    movzx eax,byte [rcx+rdx]
    jmp .grayorpal
.widegray:
    movzx eax,word [rcx+rdx*2]
    ror ax,8
.grayorpal:
    cmp r8d,3
    jne .gray
    cmp rax,[r12-128]
    jae .black
    mov r10d,eax
    lea rax,[rax*2+rax]
    add rax,[r12-120]
    mov rcx,rax
    movzx eax,byte [rcx]
    shl eax,16
    movzx edx,byte [rcx+1]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+2]
    or eax,edx
    cmp r10,[r12-144]
    jae .palopaque
    mov rcx,[r12-136]
    movzx edx,byte [rcx+r10]
    shl edx,24
    or eax,edx
    ret
.palopaque:
    or eax,0xff000000
    ret
.gray:
    ; grayscale tRNS compares the unscaled sample (including 16-bit low byte).
    mov r10d,0xff000000
    cmp qword [r12-144],2
    jb .grayscale
    mov rcx,[r12-136]
    movzx edx,word [rcx]
    ror dx,8
    cmp eax,edx
    jne .grayscale
    xor r10d,r10d
.grayscale:
    cmp r9d,16
    jne .gray1
    shr eax,8
    jmp .graypack
.gray1:
    cmp r9d,1
    jne .g2
    imul eax,255
    jmp .graypack
.g2:
    cmp r9d,2
    jne .g4
    imul eax,85
    jmp .graypack
.g4:
    cmp r9d,4
    jne .graypack
    imul eax,17
.graypack:
    imul eax,0x010101
    or eax,r10d
    ret
.graya:
    cmp r9d,16
    je .ga16
    movzx eax,byte [rcx+rdx*2]
    movzx r10d,byte [rcx+rdx*2+1]
    shl r10d,24
    jmp .graypack
.ga16:
    movzx eax,byte [rcx+rdx*4]
    movzx r10d,byte [rcx+rdx*4+2]
    shl r10d,24
    jmp .graypack
.rgb:
    lea rdx,[rdx*2+rdx]
    cmp r9d,16
    je .rgb16index
    add rcx,rdx
    mov r10d,0xff000000
    cmp qword [r12-144],6
    jb .rgb8
    mov rdx,[r12-136]
    movzx eax,word [rdx]
    ror ax,8
    movzx r8d,byte [rcx]
    cmp eax,r8d
    jne .rgb8
    movzx eax,word [rdx+2]
    ror ax,8
    movzx r8d,byte [rcx+1]
    cmp eax,r8d
    jne .rgb8
    movzx eax,word [rdx+4]
    ror ax,8
    movzx r8d,byte [rcx+2]
    cmp eax,r8d
    jne .rgb8
    xor r10d,r10d
.rgb8:
    movzx eax,byte [rcx]
    shl eax,16
    movzx edx,byte [rcx+1]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+2]
    or eax,edx
    or eax,r10d
    ret
.rgb16index:
    lea rcx,[rcx+rdx*2]
    mov r10d,0xff000000
    cmp qword [r12-144],6
    jb .rgb16
    mov rdx,[r12-136]
    movzx eax,word [rdx]
    cmp ax,[rcx]
    jne .rgb16
    movzx eax,word [rdx+2]
    cmp ax,[rcx+2]
    jne .rgb16
    movzx eax,word [rdx+4]
    cmp ax,[rcx+4]
    jne .rgb16
    xor r10d,r10d
.rgb16:
    movzx eax,byte [rcx]
    shl eax,16
    movzx edx,byte [rcx+2]
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+4]
    or eax,edx
    or eax,r10d
    ret
.rgba:
    cmp r9d,16
    je .rgba16
    lea rcx,[rcx+rdx*4]
    movzx r10d,byte [rcx+3]
    shl r10d,24
    jmp .rgb8
.rgba16:
    lea rcx,[rcx+rdx*8]
    movzx r10d,byte [rcx+6]
    shl r10d,24
    jmp .rgb16
.black:
    mov eax,0xff000000
    ret

PngThumbRender:
    push rbp
    mov rbp,rsp
    sub rsp,3424
    ; x table entries 12 bytes, destination width <=256.
    mov rax,[r12-32]
    mov ecx,[rax+INF_OUTW]
    mov [rbp-8],rcx
    mov ecx,[rax+INF_OUTH]
    mov [rbp-16],rcx
    mov rax,[rax+INF_OUTPTR]
    mov [rbp-24],rax
    mov rax,[r12-216]
    inc rax
    mov [rbp-32],rax               ; raw row stride includes filter byte
    mov qword [rbp-112],0
    cmp qword [r12-96],8
    jne .modeok
    cmp qword [r12-104],6
    jne .tryrgb
    mov qword [rbp-112],4
    jmp .modeok
.tryrgb:
    cmp qword [r12-104],2
    jne .modeok
    cmp qword [r12-144],6
    jae .modeok
    mov qword [rbp-112],3
.modeok:
    xor ecx,ecx
.xtable:
    mov [rbp-40],rcx
    mov edx,[r12-80]
    mov r8d,[rbp-8]
    call PngThumbAxis
    mov rcx,[rbp-40]
    lea r9,[rcx*2+rcx]
    lea r10,[rbp-3200]
    cmp qword [rbp-112],0
    je .indexready
    imul eax,[rbp-112]
    imul edx,[rbp-112]
.indexready:
    mov [r10+r9*4],eax
    mov [r10+r9*4+4],edx
    mov [r10+r9*4+8],r8d
    inc rcx
    cmp rcx,[rbp-8]
    jb .xtable
    mov qword [rbp-48],0            ; y
    cmp qword [r12+PNG_ST_MODE],0
    je .yloop
    mov rax,[r12+PNG_ST_OUTY]
    mov [rbp-48],rax
    imul rax,[rbp-8]
    shl rax,2
    add [rbp-24],rax
.yloop:
    mov rcx,[r12-32]
    mov rdx,[rbp-8]
    shl rdx,3
    add rdx,256
    call BudgetCharge
    test eax,eax
    jz .fail
    mov ecx,[rbp-48]
    mov edx,[r12-88]
    mov r8d,[rbp-16]
    call PngThumbAxis
    mov [rbp-72],r8                ; fy
    cmp qword [r12+PNG_ST_MODE],0
    je .fullrows
    mov r9,[r12+PNG_ST_CUR]
    inc r9
    mov [rbp-64],r9
    cmp eax,edx
    je .same_stream_row
    mov r9,[r12+PNG_ST_PREV]
    inc r9
.same_stream_row:
    mov [rbp-56],r9
    jmp .rows_ready
.fullrows:
    imul rax,[rbp-32]
    mov r9,[r12-152]
    lea rax,[r9+rax+1]
    mov [rbp-56],rax               ; row0
    imul rdx,[rbp-32]
    lea rdx,[r9+rdx+1]
    mov [rbp-64],rdx               ; row1
.rows_ready:
    cmp qword [rbp-112],0
    jne .fastrow
    mov qword [rbp-80],0           ; x
.xloop:
    mov rax,[rbp-80]
    lea rax,[rax*2+rax]
    lea rdx,[rbp-3200]
    lea rax,[rdx+rax*4]
    mov [rbp-88],rax
    mov edx,[rax]
    mov rcx,[rbp-56]
    call PngThumbSample
    mov [rbp-96],eax
    mov rax,[rbp-88]
    mov edx,[rax]
    mov rcx,[rbp-64]
    call PngThumbSample
    mov [rbp-92],eax
    mov rax,[rbp-88]
    mov edx,[rax+4]
    mov rcx,[rbp-56]
    call PngThumbSample
    mov [rbp-104],eax
    mov rax,[rbp-88]
    mov edx,[rax+4]
    mov rcx,[rbp-64]
    call PngThumbSample
    mov [rbp-100],eax
    ; Same 2-step rounded interpolation, including alpha, as MakeThumb.
    vmovq xmm0,[rbp-96]
    vmovq xmm1,[rbp-104]
    vmovq rax,xmm0
    vmovq rdx,xmm1
    and rax,rdx
    mov rdx,0xff000000ff000000
    and rax,rdx
    cmp rax,rdx
    je .genericopaque
    vmovq [rbp-3232],xmm0
    vmovq [rbp-3224],xmm1
    lea rcx,[rbp-3232]
    mov rax,[rbp-88]
    mov edx,[rax+8]
    mov r8d,[rbp-72]
    call ThumbAlphaMix4
    jmp .genericstore
.genericopaque:
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    mov rax,[rbp-88]
    vpbroadcastw xmm2,[rax+8]
    mov eax,128
    vmovd xmm4,eax
    vpbroadcastw xmm4,xmm4
    vpsllw xmm3,xmm4,1
    vpsubw xmm3,xmm3,xmm2
    vpmullw xmm0,xmm0,xmm3
    vpmullw xmm1,xmm1,xmm2
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    mov eax,[rbp-72]
    mov edx,256
    sub edx,eax
    vmovd xmm5,edx
    vpbroadcastw xmm5,xmm5
    vmovd xmm1,eax
    vpbroadcastw xmm1,xmm1
    vpunpcklqdq xmm5,xmm5,xmm1
    vpmullw xmm0,xmm0,xmm5
    vpsrldq xmm1,xmm0,8
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
.genericstore:
    mov rcx,[rbp-24]
    mov [rcx],eax
    add qword [rbp-24],4
    inc qword [rbp-80]
    mov rax,[rbp-80]
    cmp rax,[rbp-8]
    jb .xloop
    jmp .nextrow
.fastrow:
    ; Common 8-bit RGB/RGBA: same interpolation as generic but no
    ; per-sample call. The original source channels can be swapped
    ; after interpolation; RGB loads read exactly three bytes.
    mov r8,[rbp-56]
    mov r9,[rbp-64]
    lea r10,[rbp-3200]
    mov r11,[rbp-24]
    mov r15,[rbp-8]
    lea r15,[r15*2+r15]
    lea r15,[r10+r15*4]
    mov eax,128
    vmovd xmm4,eax
    vpbroadcastw xmm4,xmm4
    mov eax,[rbp-72]
    mov edx,256
    sub edx,eax
    vmovd xmm5,edx
    vpbroadcastw xmm5,xmm5
    vmovd xmm1,eax
    vpbroadcastw xmm1,xmm1
    vpunpcklqdq xmm5,xmm5,xmm1
    cmp qword [rbp-112],4
    je .fast_rgba
.fast_rgb:
    mov r13d,[r10]
    mov r14d,[r10+4]
    movzx eax,word [r8+r13]
    movzx edx,byte [r8+r13+2]
    shl edx,16
    or eax,edx
    vmovd xmm0,eax
    movzx eax,word [r9+r13]
    movzx edx,byte [r9+r13+2]
    shl edx,16
    or eax,edx
    vpinsrd xmm0,xmm0,eax,1
    movzx eax,word [r8+r14]
    movzx edx,byte [r8+r14+2]
    shl edx,16
    or eax,edx
    vmovd xmm1,eax
    movzx eax,word [r9+r14]
    movzx edx,byte [r9+r14+2]
    shl edx,16
    or eax,edx
    vpinsrd xmm1,xmm1,eax,1
    jmp .fast_blend
.fast_rgba:
    mov eax,[r10]
    mov edx,[r10+4]
    vmovd xmm0,[r8+rax]
    vpinsrd xmm0,xmm0,[r9+rax],1
    vmovd xmm1,[r8+rdx]
    vpinsrd xmm1,xmm1,[r9+rdx],1
.fast_blend:
    cmp qword [rbp-112],4
    jne .fastopaque
    vmovq rax,xmm0
    vmovq rdx,xmm1
    and rax,rdx
    mov rdx,0xff000000ff000000
    and rax,rdx
    cmp rax,rdx
    je .fastopaque
    vmovq [rbp-3232],xmm0
    vmovq [rbp-3224],xmm1
    mov [rbp-3240],r8
    mov [rbp-3248],r9
    mov [rbp-3256],r10
    mov [rbp-3264],r11
    vmovdqu [rbp-3280],xmm4
    vmovdqu [rbp-3296],xmm5
    lea rcx,[rbp-3232]
    mov edx,[r10+8]
    mov r8d,[rbp-72]
    call ThumbAlphaMix4
    mov r8,[rbp-3240]
    mov r9,[rbp-3248]
    mov r10,[rbp-3256]
    mov r11,[rbp-3264]
    vmovdqu xmm4,[rbp-3280]
    vmovdqu xmm5,[rbp-3296]
    jmp .fastswizzle
.fastopaque:
    vpbroadcastw xmm2,[r10+8]
    vpsllw xmm3,xmm4,1
    vpsubw xmm3,xmm3,xmm2
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    vpmullw xmm0,xmm0,xmm3
    vpmullw xmm1,xmm1,xmm2
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    vpmullw xmm0,xmm0,xmm5
    vpsrldq xmm1,xmm0,8
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
.fastswizzle:
    bswap eax
    ror eax,8
    cmp qword [rbp-112],4
    je .fastalpha
    or eax,0xff000000
.fastalpha:
    mov [r11],eax
    add r11,4
    add r10,12
    cmp r10,r15
    jae .fastrowdone
    cmp qword [rbp-112],4
    je .fast_rgba
    jmp .fast_rgb
.fastrowdone:
    mov [rbp-24],r11
.nextrow:
    cmp qword [r12+PNG_ST_MODE],0
    jne .streamrow_success
    inc qword [rbp-48]
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jb .yloop
    mov rcx,[r12-32]
    mov dword [rcx+INF_DIAG1],PNG_THUMB_TAG
.streamrow_success:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; Shared existing row reconstruction. Private PNG helper; caller
; saves XMM6..15 for Win64. Streaming and full paths use identical SIMD.
PngUnfilterRow:
    cmp eax,1
    je .maybeSub
.regular:
    push rbp
    mov rbp,rsp
    sub rsp,448
    mov [rbp-8],rbx
    mov [rbp-16],rsi
    mov [rbp-24],rdi
    mov [rbp-32],r13
    mov [rbp-40],r14
    mov [rbp-48],r15
    mov [rbp-232],rcx
    mov [rbp-224],rdx
    mov [rbp-216],r8
    mov [rbp-184],r9
    mov [rbp-320],rax
    ; defiltrer en place, specialise par filtre (v19)
    cmp qword [rbp-320],0
    je .unfdone
    cmp qword [rbp-320],2
    jne .unfdispatch
    cmp qword [rbp-224],0
    je .unfdone
    mov r8,[rbp-232]
    mov r9,[rbp-224]
    xor ecx,ecx
.unfup:
    lea rax,[rcx+32]
    cmp rax,[rbp-216]
    ja .unfuptail
    vmovdqu ymm0,[r8+rcx]
    vpaddb ymm0,ymm0,[r9+rcx]
    vmovdqu [r8+rcx],ymm0
    add rcx,32
    jmp .unfup
.unfuptail:
    cmp rcx,[rbp-216]
    jae .unfupdone
    movzx eax,byte [r8+rcx]
    add al,[r9+rcx]
    mov [r8+rcx],al
    inc rcx
    jmp .unfuptail
.unfupdone:
    vzeroupper
    jmp .unfdone

.unfdispatch:
    ; v34 proto : Sub/Average/Paeth par pixel, canaux en parallele
    ; (4 lanes int32, AVX2 VEX128), bpp 3/4 (profondeur 8).
    cmp qword [rbp-184],3
    je .unfpx
    cmp qword [rbp-184],4
    jne .unfWide
.unfpx:
    mov r8,[rbp-232]               ; cur
    mov r9,[rbp-224]               ; prev ou 0
    mov rdx,[rbp-184]              ; bpp
    mov r10,[rbp-320]              ; filtre 1/3/4
    mov r11,[rbp-216]              ; limite boucle (exclusive)
    cmp rdx,3
    jne .unfpxlim
    sub r11,3                      ; load dword reste dans la ligne
.unfpxlim:
    xor ecx,ecx                    ; i
    vpxor xmm6,xmm6,xmm6           ; a = 0
    vpxor xmm7,xmm7,xmm7           ; c = 0
    vpcmpeqd xmm15,xmm15,xmm15     ; ones
    ; v43 : Sub (1) et Paeth (4) par bloc speculatif de 4 pixels.
    ; recon_spec = somme prefixe Sub du bloc + a0. Sub : exact.
    ; Paeth : verifie en vectoriel (lanes word) que pred=a pour
    ; chaque octet du bloc (pa<=pb et pa<=pc) ; si oui recon_spec
    ; est le vrai recon, sinon repli boucle par pixel existante
    ; sur ces 4 pixels. Photo libpng : pred=a 77% des octets,
    ; blocs de 4 tout-a ~57% mesures. Average (3) inchange.
    mov qword [rbp-264],0          ; drapeau repli (tous filtres)
    cmp r10,3
    je .unfpxloop
    xor r14d,r14d                  ; a0 pixel precedent
    xor r15d,r15d                  ; b du pixel precedent
    mov [rbp-376],r11              ; limite par-pixel d'origine
    lea r11,[pngSpecTab3]          ; tables shift/shift2/a0pat
    cmp rdx,3
    je .unfspectab
    lea r11,[pngSpecTab4]
.unfspectab:
    mov [rbp-352],r11              ; pour retour de repli
    xor ebx,ebx                    ; v45 : serie d'echecs k=0
.unfspecloop:
    lea rax,[rcx+16]
    cmp rax,[rbp-216]
    ja .unfspecdone                ; load xmm sortirait de la ligne
    vmovdqu xmm0,[r8+rcx]          ; filt bloc
    test r9,r9
    jz .unfspecb0
    vmovdqu xmm1,[r9+rcx]          ; b bloc
    jmp .unfspecprefix
.unfspecb0:
    vpxor xmm1,xmm1,xmm1
.unfspecprefix:
    vmovdqa xmm2,xmm0
    vpshufb xmm3,xmm2,[r11]
    vpaddb xmm2,xmm2,xmm3          ; prefixe pas bpp
    vpshufb xmm3,xmm2,[r11+16]
    vpaddb xmm2,xmm2,xmm3          ; prefixe pas 2bpp : 4 pixels
    vmovd xmm4,r14d                ; a0
    vpshufb xmm4,xmm4,[r11+32]     ; a0 repete par pixel
    vpaddb xmm2,xmm2,xmm4          ; recon_spec
    cmp r10,1
    je .unfspecstore               ; Sub : exact sans verification
    ; a_vec = recon_spec decale bpp, a0 en premier pixel
    vpshufb xmm3,xmm2,[r11]
    vmovd xmm4,r14d
    vpor xmm3,xmm3,xmm4            ; a_vec
    vpshufb xmm4,xmm1,[r11]
    vmovd xmm5,r15d
    vpor xmm4,xmm4,xmm5            ; c_vec
    vpmovzxbw ymm6,xmm3            ; a words
    vpmovzxbw ymm7,xmm1            ; b words
    vpmovzxbw ymm8,xmm4            ; c words
    vpsubw ymm9,ymm7,ymm8          ; db=b-c
    vpsubw ymm10,ymm6,ymm8         ; da=a-c
    vpaddw ymm11,ymm10,ymm9
    vpabsw ymm11,ymm11             ; pc=|da+db|
    vpabsw ymm9,ymm9               ; pa=|db|
    vpabsw ymm10,ymm10             ; pb=|da|
    vpminsw ymm12,ymm10,ymm11      ; min(pb,pc)
    vpcmpgtw ymm12,ymm9,ymm12      ; pa>min(pb,pc) = pred != a
    vpmovmskb eax,ymm12
    cmp rdx,3
    jne .unfspecchk
    and eax,0x00FFFFFF             ; 12 octets valides sur 16
.unfspecchk:
    test eax,eax
    jnz .unfspecfallback
.unfspecstore:
    cmp rdx,4
    je .unfspecstore4
    vmovq [r8+rcx],xmm2
    vpextrd eax,xmm2,2
    mov [r8+rcx+8],eax             ; 12 octets exacts
    shr eax,8
    mov r14d,eax                   ; dernier pixel recon (registre)
    xor ebx,ebx
    test r9,r9
    jz .unfspecadv3
    mov r15d,[r9+rcx+9]
    and r15d,0x00FFFFFF
.unfspecadv3:
    add rcx,12
    jmp .unfspecloop
.unfspecstore4:
    vmovdqu [r8+rcx],xmm2
    vpextrd r14d,xmm2,3
    xor ebx,ebx
    test r9,r9
    jz .unfspecadv4
    mov r15d,[r9+rcx+12]
.unfspecadv4:
    add rcx,16
    jmp .unfspecloop
.unfspecfallback:
    ; v45 Jacobi : premier octet en echec (masque word, 2 bits/octet)
    ; -> commettre les k pixels avant lui (spec exacts), 1 pixel
    ; exact par la boucle existante, reprendre le speculatif.
    ; Avant : repli 4 pixels exacts. Echecs k=0 repetes (pred=a
    ; rare) : 32 pixels par-pixel puis re-essai speculatif.
    tzcnt eax,eax
    shr eax,1                      ; octet en echec
    cmp rdx,4
    je .unfjac4
    imul eax,eax,11
    shr eax,5                      ; k = octet/3 (octet<=11)
    jmp .unfjac
.unfjac4:
    shr eax,2                      ; k = octet/4
.unfjac:
    test eax,eax
    jnz .unfjaccommit
    inc ebx
    cmp ebx,3
    jae .unfadapt
    jmp .unfjacexact               ; k=0 : 1 pixel exact, a/c=a0/prevb
.unfadapt:
    xor ebx,ebx
    mov rax,rdx
    shl rax,5                      ; 32 pixels
    add rax,rcx
    cmp rax,[rbp-376]
    jbe .unfadaptlim
    mov rax,[rbp-376]
.unfadaptlim:
    mov r11,rax
    jmp .unfjacexactsetup
.unfjaccommit:
    xor ebx,ebx
    cmp rdx,4
    je .unfjacstore4
    cmp eax,1
    je .unfjac3_1
    cmp eax,2
    je .unfjac3_2
    vmovq [r8+rcx],xmm2            ; RGB k=3 : 9 octets exacts
    vpextrd eax,xmm2,2
    mov [r8+rcx+8],al
    mov eax,3
    jmp .unfjacadv
.unfjac3_1:
    vmovd eax,xmm2
    mov [r8+rcx],ax
    shr eax,16
    mov [r8+rcx+2],al
    mov eax,1
    jmp .unfjacadv
.unfjac3_2:
    vmovd [r8+rcx],xmm2            ; RGB k=2 : 6 octets exacts
    vpextrd eax,xmm2,1
    mov [r8+rcx+4],ax
    mov eax,2
    jmp .unfjacadv
.unfjacstore4:
    cmp eax,1
    je .unfjac4_1
    cmp eax,2
    je .unfjac4_2
    vmovq [r8+rcx],xmm2            ; RGBA k=3 : 12 octets
    vpextrd [r8+rcx+8],xmm2,2
    mov eax,3
    jmp .unfjacadv
.unfjac4_1:
    vmovd [r8+rcx],xmm2
    mov eax,1
    jmp .unfjacadv
.unfjac4_2:
    vmovq [r8+rcx],xmm2
    mov eax,2
.unfjacadv:
    imul rax,rdx
    add rcx,rax
    mov rax,rcx
    sub rax,rdx                    ; dernier pixel committe
    mov r14d,[r8+rax]
    test r9,r9
    jz .unfjacmask
    mov r15d,[r9+rax]
.unfjacmask:
    cmp rdx,3
    jne .unfjacexact
    and r14d,0x00FFFFFF
    and r15d,0x00FFFFFF
.unfjacexact:
    lea r11,[rcx+rdx]              ; 1 pixel exact
.unfjacexactsetup:
    vmovd xmm6,r14d
    vpmovzxbd xmm6,xmm6            ; a
    vmovd xmm7,r15d
    vpmovzxbd xmm7,xmm7            ; c
    vpcmpeqd xmm15,xmm15,xmm15
    mov qword [rbp-264],1
    jmp .unfpxloop
.unfspecdone:
    ; queue de ligne : boucle par pixel, a/c depuis a0/prevb
    vmovd xmm6,r14d
    vpmovzxbd xmm6,xmm6
    vmovd xmm7,r15d
    vpmovzxbd xmm7,xmm7
    vpcmpeqd xmm15,xmm15,xmm15
    mov r11,[rbp-376]
    jmp .unfpxloop
.unfpxloop:
    cmp rcx,r11
    jae .unfpxtail
    vmovd xmm0,[r8+rcx]            ; filt
    vpmovzxbd xmm0,xmm0
    test r9,r9
    jz .unfpxb0
    vmovd xmm1,[r9+rcx]            ; b
    vpmovzxbd xmm1,xmm1
    jmp .unfpxpred
.unfpxb0:
    vpxor xmm1,xmm1,xmm1
.unfpxpred:
    cmp r10,1
    je .unfpxsub
    cmp r10,3
    je .unfpxavg
    ; Paeth : pa=|b-c| pb=|a-c| pc=|a+b-2c|
    vpsubd xmm2,xmm1,xmm7
    vpsubd xmm3,xmm6,xmm7
    vpaddd xmm4,xmm2,xmm3
    vpabsd xmm2,xmm2              ; pa
    vpabsd xmm3,xmm3              ; pb
    vpabsd xmm4,xmm4              ; pc
    vpminud xmm8,xmm3,xmm4
    vpcmpeqd xmm9,xmm8,xmm3
    vpblendvb xmm5,xmm7,xmm1,xmm9
    vpminud xmm8,xmm2,xmm8
    vpcmpeqd xmm9,xmm8,xmm2
    vpblendvb xmm5,xmm5,xmm6,xmm9
    jmp .unfpxadd
.unfpxsub:
    vmovdqa xmm5,xmm6
    jmp .unfpxadd
.unfpxavg:
    vpaddd xmm5,xmm6,xmm1
    vpsrld xmm5,xmm5,1
.unfpxadd:
    vpaddd xmm0,xmm0,xmm5          ; recon (mod 256 a l'extraction)
    vpand xmm6,xmm0,[pngMask255]   ; a suivant
    vmovdqa xmm7,xmm1              ; c suivant = b
    vpshufb xmm0,xmm0,[pngPackLow]
    cmp rdx,4
    je .unfpxst4
    vmovd eax,xmm0
    mov [r8+rcx],ax
    shr eax,16
    mov [r8+rcx+2],al
    add rcx,3
    jmp .unfpxloop
.unfpxst4:
    vmovd [r8+rcx],xmm0
    add rcx,4
    jmp .unfpxloop
.unfpxtail:
    cmp qword [rbp-264],0
    je .unfpxtail2
    mov qword [rbp-264],0
    ; a0/prevb = dernier pixel traite par le repli
    mov rax,rcx
    sub rax,rdx
    mov r14d,[r8+rax]
    cmp rdx,3
    jne .unfspecfb4
    and r14d,0x00FFFFFF
.unfspecfb4:
    test r9,r9
    jz .unfspecfb6
    mov rax,rcx
    sub rax,rdx
    mov r15d,[r9+rax]
    cmp rdx,3
    jne .unfspecfb6
    and r15d,0x00FFFFFF
.unfspecfb6:
    mov r11,[rbp-352]              ; tables speculatives
    jmp .unfspecloop
.unfpxtail2:
    cmp rcx,[rbp-216]
    jae .unfdone
    jmp .unfscalar_tail            ; r8,r9,rdx,r10,rcx deja poses
.unfWide:
    ; Lanes are channels, not neighboring pixels.
    mov r8,[rbp-232]
    mov r9,[rbp-224]
    mov rdx,[rbp-184]
    mov r10,[rbp-320]
    xor ecx,ecx
    cmp r10,3
    jb .unfscalar
    cmp rdx,1
    je .unfWideGo
    cmp rdx,2
    je .unfWideGo
    cmp rdx,6
    je .unfWideGo
    cmp rdx,8
    jne .unfscalar
.unfWideGo:
    vpxor xmm6,xmm6,xmm6           ; reconstructed predecessor
    vpxor xmm7,xmm7,xmm7           ; above predecessor
    vpcmpeqw xmm15,xmm15,xmm15
    vpsrlw xmm15,xmm15,8           ; 255 in every lane
    mov r11,[rbp-216]
.unfWideLoop:
    lea rax,[rcx+8]
    cmp rax,r11
    ja .unfpxtail2
    vpmovzxbw xmm0,[r8+rcx]
    vpxor xmm1,xmm1,xmm1
    test r9,r9
    jz .unfWidePred
    vpmovzxbw xmm1,[r9+rcx]
.unfWidePred:
    cmp r10,3
    je .unfWideAvg
    vpsubw xmm2,xmm1,xmm7          ; b-c
    vpsubw xmm3,xmm6,xmm7          ; a-c
    vpaddw xmm4,xmm2,xmm3
    vpabsw xmm2,xmm2
    vpabsw xmm3,xmm3
    vpabsw xmm4,xmm4
    vpminuw xmm8,xmm3,xmm4
    vpcmpeqw xmm9,xmm8,xmm3
    vpblendvb xmm5,xmm7,xmm1,xmm9 ; pb <= pc
    vpminuw xmm8,xmm2,xmm8
    vpcmpeqw xmm9,xmm8,xmm2
    vpblendvb xmm5,xmm5,xmm6,xmm9 ; pa <= min(pb,pc)
    jmp .unfWideAdd
.unfWideAvg:
    vpaddw xmm5,xmm6,xmm1
    vpsrlw xmm5,xmm5,1
.unfWideAdd:
    vpaddw xmm0,xmm0,xmm5
    vpand xmm6,xmm0,xmm15
    vmovdqa xmm7,xmm1
    vpackuswb xmm0,xmm6,xmm6
    cmp rdx,8
    je .unfWide8
    cmp rdx,6
    je .unfWide6
    vmovd eax,xmm0
    cmp rdx,2
    je .unfWide2
    mov [r8+rcx],al
    inc rcx
    jmp .unfWideLoop
.unfWide2:
    mov [r8+rcx],ax
    add rcx,2
    jmp .unfWideLoop
.unfWide6:
    vmovd [r8+rcx],xmm0
    vpextrw eax,xmm0,2
    mov [r8+rcx+4],ax
    add rcx,6
    jmp .unfWideLoop
.unfWide8:
    vmovq [r8+rcx],xmm0
    add rcx,8
    jmp .unfWideLoop
.unfscalar:
    mov r8,[rbp-232]               ; cur
    mov r9,[rbp-224]               ; prev ou 0
    mov rdx,[rbp-184]              ; bpp
    mov r10,[rbp-320]              ; filtre
    xor ecx,ecx                    ; i
.unfscalar_tail:
.unfloop:
    cmp rcx,[rbp-216]
    jae .unfdone
    xor eax,eax                    ; a
    cmp rcx,rdx
    jb .noa
    mov r11,rcx
    sub r11,rdx
    movzx eax,byte [r8+r11]
.noa:
    xor esi,esi                    ; b
    xor edi,edi                    ; c
    test r9,r9
    jz .nob
    movzx esi,byte [r9+rcx]
    cmp rcx,rdx
    jb .nob
    mov r11,rcx
    sub r11,rdx
    movzx edi,byte [r9+r11]
.nob:
    cmp r10,1
    je .preddone                   ; pred=a
    cmp r10,3
    je .predavg
    ; Paeth registres
    mov r11d,eax
    add r11d,esi
    sub r11d,edi                   ; p
    mov [rbp-336],rax
    mov [rbp-344],rsi
    mov [rbp-352],rdi
    mov eax,r11d
    sub eax,[rbp-336]
    jns .pa1
    neg eax
.pa1:
    mov edx,r11d
    sub edx,[rbp-344]
    jns .pb1
    neg edx
.pb1:
    mov r11d,r11d
    sub r11d,[rbp-352]
    jns .pc1
    neg r11d
.pc1:
    cmp eax,edx
    ja .paethb
    cmp eax,r11d
    ja .paethb
    mov rax,[rbp-336]
    jmp .paethdone
.paethb:
    cmp edx,r11d
    ja .paethc
    mov rax,[rbp-344]
    jmp .paethdone
.paethc:
    mov rax,[rbp-352]
.paethdone:
    mov rdx,[rbp-184]
    jmp .preddone
.predavg:
    add eax,esi
    shr eax,1
.preddone:
    add al,[r8+rcx]
    mov [r8+rcx],al
    inc rcx
    jmp .unfloop
.unfdone:
    mov rbx,[rbp-8]
    mov rsi,[rbp-16]
    mov rdi,[rbp-24]
    mov r13,[rbp-32]
    mov r14,[rbp-40]
    mov r15,[rbp-48]
    vzeroupper
    leave
    ret
.maybeSub:
    ; V84: Sub never depends on the previous row. For all six valid
    ; PNG byte strides, a bytewise prefix scan replaces the general
    ; predictor. All loads/stores stay inside this scanline, including tail.
    cmp r8,32
    jb .regular
    cmp r9,4
    je .sub4
    cmp r9,1
    je .sub1
    cmp r9,2
    je .sub2
    cmp r9,3
    je .sub3
    cmp r9,6
    je .sub6
    cmp r9,8
    jne .regular
%macro PNG_SUB_FAST 3
.sub%1:
    vpxor xmm0,xmm0,xmm0             ; repeated carry pixel
    mov r10,rcx
%%blocks:
    vmovdqu xmm1,[r10]
%assign PNG_SUB_STEP %1
%rep %2
    vpslldq xmm2,xmm1,PNG_SUB_STEP
    vpaddb xmm1,xmm1,xmm2
%assign PNG_SUB_STEP PNG_SUB_STEP*2
%endrep
%if %1 == 4
    vpshufd xmm2,xmm1,0ffh
%elif %1 == 8
    vpunpckhqdq xmm2,xmm1,xmm1
%else
    vpsrldq xmm2,xmm1,16-%1
    %3 xmm2,xmm2
%endif
    vpaddb xmm1,xmm1,xmm0
    vpaddb xmm0,xmm0,xmm2           ; carry chain = one byte addition
    vmovdqu [r10],xmm1
    add r10,16
    sub r8,16
    cmp r8,16
    jae %%blocks
    test r8,r8
    jz %%done
%%tail:
    mov al,[r10-%1]
    add [r10],al
    inc r10
    dec r8
    jnz %%tail
%%done:
    ret
%endmacro
    PNG_SUB_FAST 8,1,vpbroadcastq
    PNG_SUB_FAST 4,2,vpbroadcastd
    PNG_SUB_FAST 2,3,vpbroadcastw
    PNG_SUB_FAST 1,4,vpbroadcastb
%undef PNG_SUB_STEP
%unmacro PNG_SUB_FAST 3
%macro PNG_SUB_FAST12 2
.sub%1:
    vpxor xmm0,xmm0,xmm0
    vmovdqu xmm4,[rel %2]
    mov r10,rcx
%%blocks:
    vmovdqu xmm1,[r10]              ; safe if >=16; commit only 12
    vpslldq xmm2,xmm1,%1
    vpaddb xmm1,xmm1,xmm2
%if %1 == 3
    vpslldq xmm2,xmm1,6
    vpaddb xmm1,xmm1,xmm2
%endif
    vpshufb xmm2,xmm1,xmm4
    vpaddb xmm1,xmm1,xmm0
    vpaddb xmm0,xmm0,xmm2
    vmovq [r10],xmm1
    vpextrd [r10+8],xmm1,2
    add r10,12
    sub r8,12
    cmp r8,16
    jae %%blocks
    test r8,r8
    jz %%done
%%tail:
    mov al,[r10-%1]
    add [r10],al
    inc r10
    dec r8
    jnz %%tail
%%done:
    ret
%endmacro
    PNG_SUB_FAST12 3,pngSubCarry3
    PNG_SUB_FAST12 6,pngSubCarry6
%unmacro PNG_SUB_FAST12 2

; Streaming PNG uses the same DEFLATE parser and exact row filter/render.
; On compaction only the *filtered* last 32K bytes remain for DEFLATE.
; The two defiltered staging rows never alias LZ77 history.
; r12 points to PNG frame. All lengths are bounded before allocations.
PngStreamBound:
    mov rax,[r12-160]
    sub rax,[r12+PNG_ST_OFFSET]
    cmp qword [r12+PNG_ST_MODE],0
    je .done
    cmp rax,PNG_ST_CAP
    jbe .done
    mov eax,PNG_ST_CAP
.done:
    add rax,[r12-152]
    mov [r12-376],rax
    ret

; Consume new physical bytes, defilter complete rows, preserve exact
; LZ77 suffix. Return new physical cursor or -1 on invalid/budget.
; Preserve all compressed-loop nonvolatile registers and parent's rbp.
PngStreamFlush:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rbx
    mov [rbp-16],rsi
    mov [rbp-24],rdi
    mov [rbp-32],r13
    mov [rbp-40],r14
    mov [rbp-48],r15
    mov [rbp-56],rcx
    cmp rcx,PNG_ST_CAP
    ja .fail
    sub rcx,[r12+PNG_ST_HISTORY]
    jb .fail
    mov rbx,rcx
    mov rsi,[r12-152]
    add rsi,[r12+PNG_ST_HISTORY]
.consume:
    test rbx,rbx
    jz .compact
    mov rax,[r12+PNG_ST_STRIDE]
    sub rax,[r12+PNG_ST_FILL]
    cmp rax,rbx
    cmova rax,rbx
    mov rcx,rax
    sub rbx,rax
    mov rdi,[r12+PNG_ST_CUR]
    add rdi,[r12+PNG_ST_FILL]
    add [r12+PNG_ST_FILL],rax
    rep movsb
    mov rax,[r12+PNG_ST_FILL]
    cmp rax,[r12+PNG_ST_STRIDE]
    jne .consume
    call PngStreamRow
    test eax,eax
    jz .fail
    jmp .consume
.compact:
    mov rcx,[rbp-56]
    mov edx,32768
    cmp rcx,rdx
    cmovb rdx,rcx
    sub rcx,rdx
    add [r12+PNG_ST_OFFSET],rcx
    mov [r12+PNG_ST_HISTORY],rdx
    mov rsi,[r12-152]
    mov rdi,rsi
    add rsi,rcx
    mov rcx,rdx
    rep movsb                     ; forward copy, dst<=src
    call PngStreamBound
    mov rax,[r12+PNG_ST_HISTORY]
    jmp .return
.fail:
    mov rax,-1
.return:
    mov rbx,[rbp-8]
    mov rsi,[rbp-16]
    mov rdi,[rbp-24]
    mov r13,[rbp-32]
    mov r14,[rbp-40]
    mov r15,[rbp-48]
    leave
    ret

PngStreamRow:
    push rbp
    mov rbp,rsp
    sub rsp,80
    mov [rbp-8],rbx
    mov [rbp-16],rsi
    mov [rbp-24],rdi
    mov [rbp-32],r13
    mov [rbp-40],r14
    mov [rbp-48],r15
    mov rcx,[r12-32]
    mov byte [rcx+INF_DETAIL],13
    mov rax,[r12+PNG_ST_ROW]
    cmp rax,[r12-88]
    jae .fail
    mov rdx,[r12+PNG_ST_STRIDE]
    dec rdx
    shr rdx,4
    add rdx,256
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rcx,[r12+PNG_ST_CUR]
    movzx eax,byte [rcx]
    cmp eax,4
    ja .fail
    inc rcx
    mov rdx,[r12+PNG_ST_PREV]
    inc rdx
    cmp qword [r12+PNG_ST_ROW],0
    jne .prevok
    xor edx,edx
.prevok:
    mov r8,[r12+PNG_ST_STRIDE]
    dec r8
    mov r9,[r12-184]
    call PngUnfilterRow
    ; Subsequent DEFLATE EOF/corruption still has inflate detail.
    mov rcx,[r12-32]
    mov byte [rcx+INF_DETAIL],12
.outloop:
    mov ecx,[r12+PNG_ST_OUTY]
    mov rax,[r12-32]
    cmp ecx,[rax+INF_OUTH]
    jae .swap
    mov r8d,[rax+INF_OUTH]
    mov edx,[r12-88]
    call PngThumbAxis
    cmp rdx,[r12+PNG_ST_ROW]
    ja .swap
    jb .fail                       ; impossible monotone y mapping
    call PngThumbRender
    test eax,eax
    jz .fail
    inc qword [r12+PNG_ST_OUTY]
    jmp .outloop
.swap:
    mov rax,[r12+PNG_ST_CUR]
    xchg rax,[r12+PNG_ST_PREV]
    mov [r12+PNG_ST_CUR],rax
    inc qword [r12+PNG_ST_ROW]
    mov qword [r12+PNG_ST_FILL],0
    mov eax,1
    jmp .return
.fail:
    xor eax,eax
.return:
    mov rbx,[rbp-8]
    mov rsi,[rbp-16]
    mov rdi,[rbp-24]
    mov r13,[rbp-32]
    mov r14,[rbp-40]
    mov r15,[rbp-48]
    leave
    ret

; ---------------------------------------------------------------- JPEG
; Baseline + progressif (spectral + approximations successives), restart,
; echantillonnages quelconques H/V 1..4, gris/YCbCr/RGB/CMYK/YCCK,
; DCT scaling 1/1 1/2 1/4 1/8 (IDCT entiere tronquee, tables cosinus
; point fixe 14 bits), Huffman lookahead 10 bits packe (mot: len + symbole<<4),
; refill bitstream 32 bits SWAR sans FF. Aucun appel externe.
; work : quant 4x64 int16 @0, tables Huffman DC @4096 (4x4096),
;        AC @20480 (4x4096), composants @36864 (4x160),
;        bloc coeff int32[64] @40960, tmp IDCT int32[64] @41216,
;        plans composants @65536, coefficients progressif ensuite.
%define JPG_QUANT 0
%define JPG_HDC 4096
%define JPG_HAC 20480
%define JPG_COMP 36864
%define JPG_BLOCK 40960
%define JPG_TMP 41216
%define JPG_MULTI 45056                ; v43 : tables multi AC 4x8 Kio
%define JPG_PLANES 81920             ; v43 : plans apres les tables multi
; composant (160 o) : +0 id +8 h +16 v +24 tq +32 dcTab +40 acTab
;  +48 blocksX +56 blocksY +64 dcPred +72 planePtr +80 planeW +88 planeH
;  +96 coeffPtr +104 planeBlocksX +112 planeBlocksY +120 stepX +128 stepY
;  +136 scanPos (index dans le scan courant, -1 absent)

section .data
jpgKeep2 db 1,1,1,1,1,1,1,1,1,1,0,1,1,1,0,0,0,1,1,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
jpgKeep4 db 1,1,1,0,1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
jpgKeep8 db 1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
jpgZigzag db 0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
jpgIdct8 dw 5793,8035,7568,6811,5793,4551,3135,1598
         dw 5793,6811,3135,-1598,-5793,-8035,-7568,-4551
         dw 5793,4551,-3135,-8035,-5793,1598,7568,6811
         dw 5793,1598,-7568,-4551,5793,6811,-3135,-8035
         dw 5793,-1598,-7568,4551,5793,-6811,-3135,8035
         dw 5793,-4551,-3135,8035,-5793,-1598,7568,-6811
         dw 5793,-6811,3135,1598,-5793,8035,-7568,4551
         dw 5793,-8035,7568,-6811,5793,-4551,3135,-1598
jpgIdct4 dw 5793,7568,5793,3135
         dw 5793,3135,-5793,-7568
         dw 5793,-3135,-5793,7568
         dw 5793,-7568,5793,-3135
jpgIdct2 dw 5793,5793
         dw 5793,-5793
jpgIdct1 dw 5793
; v20 : memes matrices, transposees en int32 par colonne u (vecteur sur x)
; pour l'IDCT AVX2. jpgIdct8Col[u*8+x] = jpgIdct8[x*8+u], idem en 4.
align 32
jpgIdct8Col dd 5793,5793,5793,5793,5793,5793,5793,5793
            dd 8035,6811,4551,1598,-1598,-4551,-6811,-8035
            dd 7568,3135,-3135,-7568,-7568,-3135,3135,7568
            dd 6811,-1598,-8035,-4551,4551,8035,1598,-6811
            dd 5793,-5793,-5793,5793,5793,-5793,-5793,5793
            dd 4551,-8035,1598,6811,-6811,-1598,8035,-4551
            dd 3135,-7568,7568,-3135,-3135,7568,-7568,3135
            dd 1598,-4551,6811,-8035,8035,-6811,4551,-1598
jpgIdct4Col dd 5793,5793,5793,5793
            dd 7568,3135,-3135,-7568
            dd 5793,-5793,-5793,5793
            dd 3135,-7568,7568,-3135
; constantes IDCT AVX2 : arrondi, bornes de clamp avant >>14
; (resultat = clamp(((acc+8192)>>14)+128,0,255) ; clamper acc+8192 a
;  [-128<<14, 127<<14] donne exactement le meme resultat final)
jpgIdctRnd  dq 8192,8192,8192,8192
jpgIdctHi   dq 2080768,2080768,2080768,2080768
jpgIdctLo   dq -2097152,-2097152,-2097152,-2097152
jpgC128d    dd 128
jpgC255d    dd 255
jpgAlphaD   dd 0xFF000000
jpgK91881   dd 91881
jpgK22554   dd 22554
jpgK46802   dd 46802
jpgK116130  dd 116130
; extraction des octets bas de 8 dwords (2 voies de 128 bits)
jpgPackMask db 0,4,8,12,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80
            db 0,4,8,12,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80,0x80
; duplication d'echantillons pour pas 1 (s=0), 1/2 (s=1), 1/4 (s=2)
align 16
jpgDupMask  db 0,1,2,3,4,5,6,7,0,0,0,0,0,0,0,0
            db 0,0,1,1,2,2,3,3,0,0,0,0,0,0,0,0
            db 0,0,0,0,1,1,1,1,0,0,0,0,0,0,0,0
section .text

; JpegHuffBuild(rcx=table, rdx=counts byte[16], r8=symbols byte[])
; -> eax 1 ok / 0 Kraft viole. v32 : sans ce controle, des counts
; sur-souscrits (ex. 255 codes de longueur 1) faisaient ecrire le
; lookahead a code<<(10-len) hors de la table (prouve au harnais
; guard : SIGSEGV, corruption work en production).
JpegHuffBuild:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov rdi,rcx
    vpxor ymm0,ymm0,ymm0
    xor eax,eax
.z:
    vmovdqu [rdi+rax],ymm0
    add rax,32
    cmp rax,4096
    jb .z
    vzeroupper
    ; counts + total
    mov qword [rbp-32],0
    xor r10d,r10d
.cnt:
    cmp r10d,16
    jae .cntdone
    mov rax,[rbp-16]
    movzx eax,byte [rax+r10]
    mov rcx,[rbp-8]
    lea r11,[r10+1]
    mov [rcx+r11*4],eax
    add [rbp-32],rax
    inc r10d
    jmp .cnt
.cntdone:
    cmp qword [rbp-32],256
    ja .kraftfail
    ; Kraft : left=1 ; len 1..16 : left=2*left-counts[len] ; left<0
    ; = sur-souscrit, codes canoniques hors [0,2^len), lookahead OOB.
    mov qword [rbp-88],1
    mov r11d,1
.kraft:
    cmp r11d,16
    ja .kraftok
    mov rax,[rbp-88]
    add rax,rax
    mov rcx,[rbp-8]
    mov edx,[rcx+r11*4]
    sub rax,rdx
    js .kraftfail
    mov [rbp-88],rax
    inc r11d
    jmp .kraft
.kraftok:
    ; codes canoniques par symbole (symboles deja en ordre de code)
    mov qword [rbp-40],0           ; code
    mov qword [rbp-48],0           ; index symbole
    mov r11d,1                     ; len
.lenloop:
    cmp r11d,16
    ja .lendone
    mov [rbp-56],r11
    mov rcx,[rbp-8]
    mov eax,[rcx+r11*4]
    mov [rbp-64],rax               ; count len
    xor r10d,r10d
.symloop:
    cmp r10,[rbp-64]
    jae .symdone
    mov rax,[rbp-48]
    mov rcx,[rbp-24]
    movzx eax,byte [rcx+rax]
    mov rcx,[rbp-8]
    mov rdx,[rbp-48]
    mov [rcx+rdx*2+128],ax          ; symbols tries
    mov rax,[rbp-40]
    mov [rcx+rdx*2+768],ax         ; code
    ; lookahead si len<=10, entree mot packee len|symbole<<4
    cmp qword [rbp-56],10
    ja .nola
    mov rcx,10
    sub rcx,[rbp-56]
    mov rax,[rbp-40]
    shl rax,cl
    mov [rbp-72],rax               ; premier index
    mov eax,1
    shl rax,cl
    mov [rbp-80],rax               ; nombre entrees
    xor edx,edx
.lafill:
    cmp rdx,[rbp-80]
    jae .nola
    mov rax,[rbp-72]
    add rax,rdx
    mov rcx,[rbp-8]
    lea rcx,[rcx+rax*2+1408]
    mov rax,[rbp-48]
    mov r8,[rbp-24]
    movzx eax,byte [r8+rax]
    shl eax,4
    or rax,[rbp-56]
    mov [rcx],ax
    inc rdx
    jmp .lafill
.nola:
    inc qword [rbp-40]
    inc qword [rbp-48]
    inc r10
    jmp .symloop
.symdone:
    shl qword [rbp-40],1
    mov r11,[rbp-56]
    inc r11d
    jmp .lenloop
.lendone:
    mov eax,1
    leave
    ret
.kraftfail:
    xor eax,eax
    leave
    ret

; JpegFill(rcx=n bits voulus) : cadre JPEG r12
; -40 pos -48 bitbuf -56 bitcnt -64 marqueur en attente
JpegFill:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
.loop:
    mov rax,[r12-56]
    cmp rax,[rbp-8]
    jae .done
    cmp qword [r12-64],0
    jne .pad
    mov rax,[r12-40]
    lea rcx,[rax+4]
    cmp rcx,[r12-16]
    ja .slowbyte
    mov rcx,[r12-8]
    mov eax,[rcx+rax]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz .slowbyte
    bswap eax
    mov ecx,32
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],32
    add qword [r12-40],4
    jmp .loop
.slowbyte:
    mov rax,[r12-40]
    cmp rax,[r12-16]
    jae .eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+rax]
    inc qword [r12-40]
    cmp eax,0xFF
    jne .byte
    mov rax,[r12-40]
    cmp rax,[r12-16]
    jae .eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+rax]
    cmp eax,0
    je .stuffed
    cmp eax,0xFF
    je .loop
    inc qword [r12-40]
    mov [r12-64],rax
    jmp .pad
.stuffed:
    inc qword [r12-40]
    mov eax,0xFF
.byte:
    mov ecx,56
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],8
    jmp .loop
.eof:
    mov qword [r12-64],0xD9
.pad:
    mov rax,-1
    mov rcx,[r12-56]
    shr rax,cl
    or [r12-48],rax
    mov qword [r12-56],64
.done:
    leave
    ret

; JpegReceive(rcx=n) -> rax valeur n bits (bitbuf aligne a gauche)
JpegReceive:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    test rcx,rcx
    jnz .nz
    xor eax,eax
    leave
    ret
.nz:
    call JpegFill
    mov rax,[r12-48]
    mov rcx,64
    sub rcx,[rbp-8]
    shr rax,cl
    mov [rbp-16],rax
    mov rcx,[rbp-8]
    shl qword [r12-48],cl
    mov rax,[rbp-8]
    sub [r12-56],rax
    mov rax,[rbp-16]
    leave
    ret

; JpegExtend(rcx=valeur, rdx=n) -> rax signe
JpegExtend:
    test rdx,rdx
    jz .zero
    mov r10,rcx
    mov rax,1
    lea r8,[rdx-1]
    mov ecx,r8d
    shl rax,cl
    cmp r10,rax
    jae .pos
    mov rax,1
    mov ecx,edx
    shl rax,cl
    dec rax
    sub r10,rax
    mov rax,r10
    ret
.pos:
    mov rax,r10
    ret
.zero:
    xor eax,eax
    ret

; JpegHuffDecode(rcx=table) -> rax symbole ou -1
JpegHuffDecode:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    mov ecx,10
    call JpegFill
    mov rax,[r12-48]
    shr rax,54
    mov rcx,[rbp-8]
    movzx edx,word [rcx+rax*2+1408]
    test edx,edx
    jz .slow
    mov eax,edx
    and edx,15
    mov [rbp-16],rdx
    shr eax,4
    mov [rbp-24],rax
    mov rcx,[rbp-16]
    call JpegReceive
    mov rax,[rbp-24]
    leave
    ret
.slow:
    mov qword [rbp-32],0           ; code
    mov qword [rbp-40],0           ; first
    mov qword [rbp-48],0           ; index
    mov qword [rbp-56],1           ; len
.slowloop:
    cmp qword [rbp-56],16
    ja .fail
    mov ecx,1
    call JpegReceive
    shl qword [rbp-32],1
    or [rbp-32],rax
    mov rcx,[rbp-8]
    mov rax,[rbp-56]
    mov eax,[rcx+rax*4]
    mov [rbp-64],rax
    mov rax,[rbp-32]
    sub rax,[rbp-40]
    cmp rax,[rbp-64]
    jb .found
    mov rax,[rbp-64]
    add [rbp-48],rax
    mov rax,[rbp-40]
    add rax,[rbp-64]
    shl rax,1
    mov [rbp-40],rax
    inc qword [rbp-56]
    jmp .slowloop
.found:
    mov rax,[rbp-32]
    sub rax,[rbp-40]
    add rax,[rbp-48]
    mov rcx,[rbp-8]
    movzx eax,word [rcx+rax*2+128]
    leave
    ret
.fail:
    mov rax,-1
    leave
    ret

; --- macros IDCT AVX2 (voir JpegIdctBlock.general) ---
; Trois variantes bit-identiques, choix par bloc dans .general :
;  (a) int64 avec saut des coefficients nuls (historique v20) : repli
;      exact des que max|coeff dequantise| >= 2048 (quant 16 bits ou
;      coefficients crafted, aucun debordement possible) ;
;  (b) int32 vpmulld avec saut des nuls : blocs creux (image plate) ;
;  (c) int32 vpmulld sans aucun test de zero par coefficient : blocs
;      denses (principe inspire de libjpeg-turbo, code original).
; Garde (b)/(c) : max|coeff| < 2048 sur le coin n x n lu, verifie par
; balayage AVX2 avant le choix. Alors |K|<=8035 donne, en n=8 :
; |acc ligne| <= 8*2047*8035 = 131 581 160, |tmp| <= 8032 apres
; (acc+8192)>>14, |acc colonne| <= 8*8033*8035 = 516 296 960 ; en
; n=4 : |K|<=7568, |acc ligne| <= 61 966 784, |tmp| <= 3783,
; |acc colonne| <= 114 518 976. Tous les produits et sommes tiennent
; en int32 signe, vpmulld/vpaddd sont exacts, vpsrad egale le
; decalage arithmetique scalaire, et le clamp vpminsd/vpmaxsd de
; acc+8192 a [-128<<14,127<<14] avant >>14 egale le clamp final
; [0,255] apres +128 : sortie strictement identique a (a).
; IDCT8_U u : acc += coeff[u] * colonne K8[u] (r8=ligne coeff)
%macro IDCT8_U 1
    cmp dword [r8+%1*4],0
    je %%skip
    vpbroadcastd ymm2,[r8+%1*4]
    vmovdqa ymm3,[jpgIdct8Col+%1*32]
    vpmuldq ymm4,ymm2,ymm3
    vpaddq ymm0,ymm0,ymm4
    vpshufd ymm3,ymm3,0x31
    vpmuldq ymm4,ymm2,ymm3
    vpaddq ymm1,ymm1,ymm4
%%skip:
%endmacro
; IDCT8_V v : acc += tmp[v] * K[Y][v] (r9=tmp, rax=jpgIdct8Col+Y*4)
%macro IDCT8_V 1
    vmovdqu ymm3,[r9+%1*32]
    vptest ymm3,ymm3
    jz %%skip
    vpbroadcastd ymm2,[rax+%1*32]
    vpmuldq ymm4,ymm3,ymm2
    vpaddq ymm0,ymm0,ymm4
    vpshufd ymm3,ymm3,0x31
    vpmuldq ymm4,ymm3,ymm2
    vpaddq ymm1,ymm1,ymm4
%%skip:
%endmacro
; IDCT8_FIN : acc -> 8 octets clampes dans xmm0 (bas) / ymm0 haut
%macro IDCT8_FIN 0
    vpaddq ymm0,ymm0,ymm14
    vpaddq ymm1,ymm1,ymm14
    vpcmpgtq ymm4,ymm0,ymm12
    vpblendvb ymm0,ymm0,ymm12,ymm4
    vpcmpgtq ymm4,ymm13,ymm0
    vpblendvb ymm0,ymm0,ymm13,ymm4
    vpcmpgtq ymm4,ymm1,ymm12
    vpblendvb ymm1,ymm1,ymm12,ymm4
    vpcmpgtq ymm4,ymm13,ymm1
    vpblendvb ymm1,ymm1,ymm13,ymm4
    vpsrlq ymm0,ymm0,14
    vpsrlq ymm1,ymm1,14
    vpaddd ymm0,ymm0,ymm11
    vpaddd ymm1,ymm1,ymm11
    vpshufd ymm0,ymm0,0x08
    vpshufd ymm1,ymm1,0x08
    vpunpckldq ymm0,ymm0,ymm1
    vpshufb ymm0,ymm0,[jpgPackMask]
%endmacro
; variantes int32 : un seul accumulateur, vpmulld (garde ci-dessus)
%macro IDCT8_U32S 1
    cmp dword [r8+%1*4],0
    je %%skip
    vpbroadcastd ymm2,[r8+%1*4]
    vmovdqa ymm3,[jpgIdct8Col+%1*32]
    vpmulld ymm4,ymm2,ymm3
    vpaddd ymm0,ymm0,ymm4
%%skip:
%endmacro
%macro IDCT8_U32N 1
    vpbroadcastd ymm2,[r8+%1*4]
    vmovdqa ymm3,[jpgIdct8Col+%1*32]
    vpmulld ymm4,ymm2,ymm3
    vpaddd ymm0,ymm0,ymm4
%endmacro
%macro IDCT8_V32S 1
    vmovdqu ymm3,[r9+%1*32]
    vptest ymm3,ymm3
    jz %%skip
    vpbroadcastd ymm2,[rax+%1*32]
    vpmulld ymm4,ymm3,ymm2
    vpaddd ymm0,ymm0,ymm4
%%skip:
%endmacro
%macro IDCT8_V32N 1
    vmovdqu ymm3,[r9+%1*32]
    vpbroadcastd ymm2,[rax+%1*32]
    vpmulld ymm4,ymm3,ymm2
    vpaddd ymm0,ymm0,ymm4
%endmacro
%macro IDCT8_FIN32 0
    vpaddd ymm0,ymm0,ymm14
    vpminsd ymm0,ymm0,ymm12
    vpmaxsd ymm0,ymm0,ymm13
    vpsrad ymm0,ymm0,14
    vpaddd ymm0,ymm0,ymm11
    vpshufb ymm0,ymm0,[jpgPackMask]
%endmacro
%macro IDCT4_U 1
    cmp dword [r8+%1*4],0
    je %%skip
    vpbroadcastd xmm2,[r8+%1*4]
    vmovdqa xmm3,[jpgIdct4Col+%1*16]
    vpmuldq xmm4,xmm2,xmm3
    vpaddq xmm0,xmm0,xmm4
    vpshufd xmm3,xmm3,0x31
    vpmuldq xmm4,xmm2,xmm3
    vpaddq xmm1,xmm1,xmm4
%%skip:
%endmacro
%macro IDCT4_V 1
    vmovdqu xmm3,[r9+%1*16]
    vptest xmm3,xmm3
    jz %%skip
    vpbroadcastd xmm2,[rax+%1*16]
    vpmuldq xmm4,xmm3,xmm2
    vpaddq xmm0,xmm0,xmm4
    vpshufd xmm3,xmm3,0x31
    vpmuldq xmm4,xmm3,xmm2
    vpaddq xmm1,xmm1,xmm4
%%skip:
%endmacro
%macro IDCT4_FIN 0
    vpaddq xmm0,xmm0,xmm14
    vpaddq xmm1,xmm1,xmm14
    vpcmpgtq xmm4,xmm0,xmm12
    vpblendvb xmm0,xmm0,xmm12,xmm4
    vpcmpgtq xmm4,xmm13,xmm0
    vpblendvb xmm0,xmm0,xmm13,xmm4
    vpcmpgtq xmm4,xmm1,xmm12
    vpblendvb xmm1,xmm1,xmm12,xmm4
    vpcmpgtq xmm4,xmm13,xmm1
    vpblendvb xmm1,xmm1,xmm13,xmm4
    vpsrlq xmm0,xmm0,14
    vpsrlq xmm1,xmm1,14
    vpaddd xmm0,xmm0,xmm11
    vpaddd xmm1,xmm1,xmm11
    vpshufd xmm0,xmm0,0x08
    vpshufd xmm1,xmm1,0x08
    vpunpckldq xmm0,xmm0,xmm1
    vpshufb xmm0,xmm0,[jpgPackMask]
%endmacro
%macro IDCT4_U32S 1
    cmp dword [r8+%1*4],0
    je %%skip
    vpbroadcastd xmm2,[r8+%1*4]
    vmovdqa xmm3,[jpgIdct4Col+%1*16]
    vpmulld xmm4,xmm2,xmm3
    vpaddd xmm0,xmm0,xmm4
%%skip:
%endmacro
%macro IDCT4_U32N 1
    vpbroadcastd xmm2,[r8+%1*4]
    vmovdqa xmm3,[jpgIdct4Col+%1*16]
    vpmulld xmm4,xmm2,xmm3
    vpaddd xmm0,xmm0,xmm4
%endmacro
%macro IDCT4_V32S 1
    vmovdqu xmm3,[r9+%1*16]
    vptest xmm3,xmm3
    jz %%skip
    vpbroadcastd xmm2,[rax+%1*16]
    vpmulld xmm4,xmm3,xmm2
    vpaddd xmm0,xmm0,xmm4
%%skip:
%endmacro
%macro IDCT4_V32N 1
    vmovdqu xmm3,[r9+%1*16]
    vpbroadcastd xmm2,[rax+%1*16]
    vpmulld xmm4,xmm3,xmm2
    vpaddd xmm0,xmm0,xmm4
%endmacro
%macro IDCT4_FIN32 0
    vpaddd xmm0,xmm0,xmm14
    vpminsd xmm0,xmm0,xmm12
    vpmaxsd xmm0,xmm0,xmm13
    vpsrad xmm0,xmm0,14
    vpaddd xmm0,xmm0,xmm11
    vpshufb xmm0,xmm0,[jpgPackMask]
%endmacro
; corps IDCT n=8 genere pour les 3 variantes (param : 0 int64 saut,
; 1 int32 saut, 2 int32 sans test). Lignes entierement nulles sautees
; dans les trois cas (vptest de ligne, pas par coefficient).
%macro IDCT8_BODY 1
%if %1=0
    vmovdqa ymm12,[jpgIdctHi]
    vmovdqa ymm13,[jpgIdctLo]
    vmovdqa ymm14,[jpgIdctRnd]
%else
    vpbroadcastd ymm12,[jpgIdctHi]
    vpbroadcastd ymm13,[jpgIdctLo]
    vpbroadcastd ymm14,[jpgIdctRnd]
%endif
    vpbroadcastd ymm11,[jpgC128d]
    mov r8,[rbp-32]                ; coefficients, ligne courante
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    lea r9,[rax+JPG_TMP]           ; tmp int32[64]
    xor edx,edx                    ; y
%%y:
    vmovdqu ymm3,[r8]
    vptest ymm3,ymm3
    jz %%yzero
    vpxor ymm0,ymm0,ymm0
%if %1=0
    vpxor ymm1,ymm1,ymm1           ; acc x impairs (int64)
    IDCT8_U 0
    IDCT8_U 1
    IDCT8_U 2
    IDCT8_U 3
    IDCT8_U 4
    IDCT8_U 5
    IDCT8_U 6
    IDCT8_U 7
    vpaddq ymm0,ymm0,ymm14
    vpaddq ymm1,ymm1,ymm14
    vpsrlq ymm0,ymm0,14
    vpsrlq ymm1,ymm1,14
    vpshufd ymm0,ymm0,0x08
    vpshufd ymm1,ymm1,0x08
    vpunpckldq ymm0,ymm0,ymm1
%elif %1=1
    IDCT8_U32S 0
    IDCT8_U32S 1
    IDCT8_U32S 2
    IDCT8_U32S 3
    IDCT8_U32S 4
    IDCT8_U32S 5
    IDCT8_U32S 6
    IDCT8_U32S 7
    vpaddd ymm0,ymm0,ymm14
    vpsrad ymm0,ymm0,14
%else
    IDCT8_U32N 0
    IDCT8_U32N 1
    IDCT8_U32N 2
    IDCT8_U32N 3
    IDCT8_U32N 4
    IDCT8_U32N 5
    IDCT8_U32N 6
    IDCT8_U32N 7
    vpaddd ymm0,ymm0,ymm14
    vpsrad ymm0,ymm0,14
%endif
    vmovdqu [r9],ymm0
    jmp %%ynext
%%yzero:
    vpxor ymm0,ymm0,ymm0
    vmovdqu [r9],ymm0
%%ynext:
    add r8,32
    add r9,32
    inc edx
    cmp edx,8
    jb %%y
    sub r9,256                     ; tmp base
    mov r11,[rbp-8]                ; composant
    mov rax,[rbp-24]
    shl rax,3
    imul rax,[r11+80]              ; by*8*planeW
    mov r10,[rbp-16]
    shl r10,3                      ; bx*8
    add rax,r10
    add rax,[r11+72]               ; planePtr
    mov r10,rax                    ; destination ligne Y
    mov rcx,[r11+80]               ; planeW
    xor edx,edx                    ; Y
%%Y:
    lea rax,[jpgIdct8Col]
    lea rax,[rax+rdx*4]            ; K[Y][v] a [rax+v*32]
    vpxor ymm0,ymm0,ymm0
%if %1=0
    vpxor ymm1,ymm1,ymm1
    IDCT8_V 0
    IDCT8_V 1
    IDCT8_V 2
    IDCT8_V 3
    IDCT8_V 4
    IDCT8_V 5
    IDCT8_V 6
    IDCT8_V 7
    IDCT8_FIN
%elif %1=1
    IDCT8_V32S 0
    IDCT8_V32S 1
    IDCT8_V32S 2
    IDCT8_V32S 3
    IDCT8_V32S 4
    IDCT8_V32S 5
    IDCT8_V32S 6
    IDCT8_V32S 7
    IDCT8_FIN32
%else
    IDCT8_V32N 0
    IDCT8_V32N 1
    IDCT8_V32N 2
    IDCT8_V32N 3
    IDCT8_V32N 4
    IDCT8_V32N 5
    IDCT8_V32N 6
    IDCT8_V32N 7
    IDCT8_FIN32
%endif
    vmovd [r10],xmm0
    vextracti128 xmm4,ymm0,1
    vmovd [r10+4],xmm4
    add r10,rcx
    inc edx
    cmp edx,8
    jb %%Y
    vzeroupper
    leave
    ret
%endmacro
; corps IDCT n=4, memes variantes (coefficients au pas de ligne 8)
%macro IDCT4_BODY 1
%if %1=0
    vmovdqa ymm12,[jpgIdctHi]
    vmovdqa ymm13,[jpgIdctLo]
    vmovdqa ymm14,[jpgIdctRnd]
%else
    vpbroadcastd ymm12,[jpgIdctHi]
    vpbroadcastd ymm13,[jpgIdctLo]
    vpbroadcastd ymm14,[jpgIdctRnd]
%endif
    vpbroadcastd ymm11,[jpgC128d]
    mov r8,[rbp-32]
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    lea r9,[rax+JPG_TMP]
    xor edx,edx                    ; y
%%y:
    vmovdqu xmm3,[r8]
    vptest xmm3,xmm3
    jz %%yzero
    vpxor xmm0,xmm0,xmm0
%if %1=0
    vpxor xmm1,xmm1,xmm1
    IDCT4_U 0
    IDCT4_U 1
    IDCT4_U 2
    IDCT4_U 3
    vpaddq xmm0,xmm0,xmm14
    vpaddq xmm1,xmm1,xmm14
    vpsrlq xmm0,xmm0,14
    vpsrlq xmm1,xmm1,14
    vpshufd xmm0,xmm0,0x08
    vpshufd xmm1,xmm1,0x08
    vpunpckldq xmm0,xmm0,xmm1
%elif %1=1
    IDCT4_U32S 0
    IDCT4_U32S 1
    IDCT4_U32S 2
    IDCT4_U32S 3
    vpaddd xmm0,xmm0,xmm14
    vpsrad xmm0,xmm0,14
%else
    IDCT4_U32N 0
    IDCT4_U32N 1
    IDCT4_U32N 2
    IDCT4_U32N 3
    vpaddd xmm0,xmm0,xmm14
    vpsrad xmm0,xmm0,14
%endif
    vmovdqu [r9],xmm0
    jmp %%ynext
%%yzero:
    vpxor xmm0,xmm0,xmm0
    vmovdqu [r9],xmm0
%%ynext:
    add r8,32                      ; coefficients : pas de ligne 8 int32
    add r9,16
    inc edx
    cmp edx,4
    jb %%y
    sub r9,64
    mov r11,[rbp-8]
    mov rax,[rbp-24]
    shl rax,2
    imul rax,[r11+80]
    mov r10,[rbp-16]
    shl r10,2
    add rax,r10
    add rax,[r11+72]
    mov r10,rax
    mov rcx,[r11+80]
    xor edx,edx                    ; Y
%%Y:
    lea rax,[jpgIdct4Col]
    lea rax,[rax+rdx*4]
    vpxor xmm0,xmm0,xmm0
%if %1=0
    vpxor xmm1,xmm1,xmm1
    IDCT4_V 0
    IDCT4_V 1
    IDCT4_V 2
    IDCT4_V 3
    IDCT4_FIN
%elif %1=1
    IDCT4_V32S 0
    IDCT4_V32S 1
    IDCT4_V32S 2
    IDCT4_V32S 3
    IDCT4_FIN32
%else
    IDCT4_V32N 0
    IDCT4_V32N 1
    IDCT4_V32N 2
    IDCT4_V32N 3
    IDCT4_FIN32
%endif
    vmovd [r10],xmm0
    add r10,rcx
    inc edx
    cmp edx,4
    jb %%Y
    vzeroupper
    leave
    ret
%endmacro
; JpegIdctBlock(rcx=composant, rdx=bx, r8=by, r9=coeff int32[64]
; dequantises, r10d=mode n=8/n=4 choisi par l'appelant : 0 int64,
; 1 int32 saut des nuls, 2 int32 sans test. Les modes int32 exigent
; max|coeff| < 2048 sur le coin lu : l'appelant le garantit par un
; drapeau suivi a l'ecriture de chaque coefficient dequantise du
; coin (baseline : DC + AC gardes ; finition progressive : boucle
; de dequantisation du coin), drapeau leve -> mode 0. Densite :
; baseline par la position k finale (EOB), progressif par popcnt
; du masque non-nuls. Un balayage du bloc ici coutait plus cher
; que le gain sur image plate (mesure, voir rapport).
; n = 8/denominateur, sortie n x n dans le plan du composant.
    align 16
JpegIdctBlock:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[r12-128]
    lea rcx,[jpgDenomToN]
    mov eax,[rcx+rax*4]            ; v42 : n sans div par bloc
    mov [rbp-40],rax               ; n
    cmp rax,1
    jne .n2check
    ; n=1 : echantillon = DC/8 + 128
    mov rax,[rbp-32]
    movsxd rax,dword [rax]
    add rax,4
    sar rax,3
    add rax,128
    cmp rax,0
    jge .n1a
    xor eax,eax
.n1a:
    cmp rax,255
    jle .n1b
    mov eax,255
.n1b:
    mov rcx,[rbp-8]
    mov rdx,[rbp-24]
    imul rdx,[rcx+80]
    add rdx,[rbp-16]
    mov rcx,[rcx+72]
    mov [rcx+rdx],al
    leave
    ret
    ; n=2 direct registres (denominateur 4, cas 640px -> 160px)
.n2check:
    cmp qword [rbp-40],2
    jne .general
    mov rcx,[rbp-32]
    movsxd rax,dword [rcx]
    movsxd rdx,dword [rcx+4]
    lea r8,[rax+rdx]
    imul r8,5793
    add r8,8192
    sar r8,14
    mov [rbp-104],r8
    sub rax,rdx
    imul rax,5793
    add rax,8192
    sar rax,14
    mov [rbp-112],rax
    movsxd rax,dword [rcx+32]
    movsxd rdx,dword [rcx+36]
    lea r8,[rax+rdx]
    imul r8,5793
    add r8,8192
    sar r8,14
    mov [rbp-120],r8
    sub rax,rdx
    imul rax,5793
    add rax,8192
    sar rax,14
    mov [rbp-128],rax
    ; colonnes + clamp, 4 echantillons
    mov rcx,[rbp-8]
    mov rax,[rbp-24]
    shl rax,1
    imul rax,[rcx+80]
    mov rdx,[rbp-16]
    shl rdx,1
    add rax,rdx
    add rax,[rcx+72]
    mov [rbp-136],rax
    mov rcx,[rbp-8]
    mov rdx,[rcx+80]
    mov [rbp-144],rdx
    mov rax,[rbp-104]
    add rax,[rbp-120]
    imul rax,5793
    add rax,8192
    sar rax,14
    add rax,128
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov rcx,[rbp-136]
    mov [rcx],al
    mov rax,[rbp-112]
    add rax,[rbp-128]
    imul rax,5793
    add rax,8192
    sar rax,14
    add rax,128
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov rcx,[rbp-136]
    mov [rcx+1],al
    mov rax,[rbp-104]
    sub rax,[rbp-120]
    imul rax,5793
    add rax,8192
    sar rax,14
    add rax,128
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov rcx,[rbp-136]
    add rcx,[rbp-144]
    mov [rcx],al
    mov rax,[rbp-112]
    sub rax,[rbp-128]
    imul rax,5793
    add rax,8192
    sar rax,14
    add rax,128
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov rcx,[rbp-136]
    add rcx,[rbp-144]
    mov [rcx+1],al
    leave
    ret
.general:
    ; IDCT AVX2 n=8 / n=4, meme matrice entiere que v19/v20.
    ; Mode fourni par l'appelant (garde + densite, voir en-tete) :
    ;  0 int64 historique (exact sans borne, repli debordement) ;
    ;  1 int32 saut des nuls (bloc creux, image plate) ;
    ;  2 int32 sans test de zero par coefficient (bloc dense).
    ; Seuils mesures (voir RAPPORT-JPEG-TURBO.md) : baseline denom1
    ; k final <=8, denom2 sans test toujours ; progressif popcnt
    ; coin <=16/64 (denom1), <=4/16 (denom2).
    cmp qword [rbp-40],8
    je .idct8mode
    cmp qword [rbp-40],4
    je .idct4mode
    leave                          ; n hors 1/2/4/8 : impossible ici
    ret
.idct8mode:
    cmp r10d,1
    je .idct8_32s
    cmp r10d,2
    je .idct8_32n
    jmp .idct8_64
.idct4mode:
    cmp r10d,1
    je .idct4_32s
    cmp r10d,2
    je .idct4_32n
    jmp .idct4_64
    align 16
.idct8_64:
    IDCT8_BODY 0
    align 16
.idct8_32s:
    IDCT8_BODY 1
    align 16
.idct8_32n:
    IDCT8_BODY 2
    align 16
.idct4_64:
    IDCT4_BODY 0
    align 16
.idct4_32s:
    IDCT4_BODY 1
    align 16
.idct4_32n:
    IDCT4_BODY 2

; JpegCompPtr(rcx=index) -> rax pointeur composant
JpegCompPtr:
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    add rax,JPG_COMP
    imul rcx,160
    add rax,rcx
    ret


; --- macros entropie inline (chemin chaud, aucun appel) ---
; JPG_ENSURE n : garantir n bits (immediat), ecrase rax,rcx
%macro JPG_ENSURE 1
%%loop:
    cmp [r12-56],%1
    jae %%done
    cmp qword [r12-64],0
    jne %%pad
    mov rax,[r12-40]
    lea rcx,[rax+4]
    cmp rcx,[r12-16]
    ja %%slow
    mov rcx,[r12-8]
    mov rax,[r12-40]
    mov eax,[rcx+rax]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz %%slow
    bswap eax
    mov ecx,32
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],32
    add qword [r12-40],4
    jmp %%loop
%%slow:
    cmp [r12-40],[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+[r12-40]]
    inc qword [r12-40]
    cmp eax,0xFF
    jne %%byte
    cmp [r12-40],[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+[r12-40]]
    cmp eax,0
    je %%stuffed
    cmp eax,0xFF
    je %%loop
    inc qword [r12-40]
    mov [r12-64],rax
    jmp %%pad
%%stuffed:
    inc qword [r12-40]
    mov eax,0xFF
%%byte:
    mov ecx,56
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],8
    jmp %%loop
%%eof:
    mov qword [r12-64],0xD9
%%pad:
    mov rax,-1
    mov rcx,[r12-56]
    shr rax,cl
    or [r12-48],rax
    mov qword [r12-56],64
%%done:
%endmacro
; JPG_ENSURE_VAR : n dans r10 (preserve), ecrase rax,rcx
%macro JPG_ENSURE_VAR 0
%%loop:
    cmp [r12-56],r10
    jae %%done
    cmp qword [r12-64],0
    jne %%pad
    mov rax,[r12-40]
    lea rcx,[rax+4]
    cmp rcx,[r12-16]
    ja %%slow
    mov rcx,[r12-8]
    mov rax,[r12-40]
    mov eax,[rcx+rax]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz %%slow
    bswap eax
    mov ecx,32
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],32
    add qword [r12-40],4
    jmp %%loop
%%slow:
    cmp [r12-40],[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+[r12-40]]
    inc qword [r12-40]
    cmp eax,0xFF
    jne %%byte
    cmp [r12-40],[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+[r12-40]]
    cmp eax,0
    je %%stuffed
    cmp eax,0xFF
    je %%loop
    inc qword [r12-40]
    mov [r12-64],rax
    jmp %%pad
%%stuffed:
    inc qword [r12-40]
    mov eax,0xFF
%%byte:
    mov ecx,56
    sub rcx,[r12-56]
    shl rax,cl
    or [r12-48],rax
    add qword [r12-56],8
    jmp %%loop
%%eof:
    mov qword [r12-64],0xD9
%%pad:
    mov rax,-1
    mov rcx,[r12-56]
    shr rax,cl
    or [r12-48],rax
    mov qword [r12-56],64
%%done:
%endmacro
; JPG_HUFF : table dans r11, symbole dans rax, ecrase rcx,rdx
%macro JPG_HUFF 0
    JPG_ENSURE 10
    mov rax,[r12-48]
    shr rax,54
    movzx edx,word [r11+rax*2+1408]
    test edx,edx
    jz %%slow
    mov eax,edx
    shr eax,4
    and edx,15
    mov rcx,rdx
    shl qword [r12-48],cl
    sub qword [r12-56],rdx
    jmp %%done
%%slow:
    mov rcx,r11
    call JpegHuffDecode
%%done:
%endmacro
; JPG_RECEIVE : n dans r10, valeur dans rax, ecrase rcx,rdx
%macro JPG_RECEIVE 0
    test r10,r10
    jz %%zero
    JPG_ENSURE_VAR
    mov rax,[r12-48]
    mov rcx,64
    sub rcx,r10
    shr rax,cl
    mov rcx,r10
    shl qword [r12-48],cl
    sub qword [r12-56],r10
    jmp %%done
%%zero:
    xor eax,eax
%%done:
%endmacro
; JPG_EXTEND : valeur rax, n r10 -> rax signe, ecrase rcx,rdx
%macro JPG_EXTEND 0
    test r10,r10
    jz %%done
    mov rdx,1
    lea rcx,[r10-1]
    shl rdx,cl
    cmp rax,rdx
    jae %%done
    mov rdx,1
    mov ecx,r10d
    shl rdx,cl
    dec rdx
    sub rax,rdx
%%done:
%endmacro

; --- macros entropie registres v19 (bloc baseline) ---
; r13=pos r14=bitbuf r15=bitcnt ; marqueur [r12-64], src [r12-8], len [r12-16]
; JPGR_ENSURE n immediat, ecrase rax,rcx,rdx
%macro JPGR_ENSURE 1
%%loop:
    cmp r15,%1
    jae %%done
    cmp qword [r12-64],0
    jne %%pad
    lea rcx,[r13+4]
    cmp rcx,[r12-16]
    ja %%slow
    mov rcx,[r12-8]
    mov eax,[rcx+r13]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz %%slow
    bswap eax
    mov ecx,32
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,32
    add r13,4
    jmp %%loop
%%slow:
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    inc r13
    cmp eax,0xFF
    jne %%byte
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    cmp eax,0
    je %%stuffed
    cmp eax,0xFF
    je %%loop
    inc r13
    mov [r12-64],rax
    jmp %%pad
%%stuffed:
    inc r13
    mov eax,0xFF
%%byte:
    mov ecx,56
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,8
    jmp %%loop
%%eof:
    mov qword [r12-64],0xD9
%%pad:
    mov rax,-1
    mov rcx,r15
    shr rax,cl
    or r14,rax
    mov r15,64
%%done:
%endmacro
; JPGR_ENSURE_VAR n=r10
%macro JPGR_ENSURE_VAR 0
%%loop:
    cmp r15,r10
    jae %%done
    cmp qword [r12-64],0
    jne %%pad
    lea rcx,[r13+4]
    cmp rcx,[r12-16]
    ja %%slow
    mov rcx,[r12-8]
    mov eax,[rcx+r13]
    mov edx,eax
    not edx
    mov ecx,edx
    sub ecx,0x01010101
    not edx
    and ecx,edx
    test ecx,0x80808080
    jnz %%slow
    bswap eax
    mov ecx,32
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,32
    add r13,4
    jmp %%loop
%%slow:
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    inc r13
    cmp eax,0xFF
    jne %%byte
    cmp r13,[r12-16]
    jae %%eof
    mov rcx,[r12-8]
    movzx eax,byte [rcx+r13]
    cmp eax,0
    je %%stuffed
    cmp eax,0xFF
    je %%loop
    inc r13
    mov [r12-64],rax
    jmp %%pad
%%stuffed:
    inc r13
    mov eax,0xFF
%%byte:
    mov ecx,56
    sub rcx,r15
    shl rax,cl
    or r14,rax
    add r15,8
    jmp %%loop
%%eof:
    mov qword [r12-64],0xD9
%%pad:
    mov rax,-1
    mov rcx,r15
    shr rax,cl
    or r14,rax
    mov r15,64
%%done:
%endmacro
; JPGR_HUFF table=r11 -> rax symbole, ecrase rcx,rdx ; slow: etat sauve/restaure
%macro JPGR_HUFF 0
    JPGR_ENSURE 10
    mov rax,r14
    shr rax,54
    movzx edx,word [r11+rax*2+1408]
    test edx,edx
    jz %%slow
    mov eax,edx
    shr eax,4
    and edx,15
    mov rcx,rdx
    shl r14,cl
    sub r15,rdx
    jmp %%done
%%slow:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    mov rcx,r11
    call JpegHuffDecode
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
%%done:
%endmacro
; JPGR_RECEIVE n=r10 -> rax, ecrase rcx,rdx
%macro JPGR_RECEIVE 0
    test r10,r10
    jz %%zero
    JPGR_ENSURE_VAR
    mov rax,r14
    mov rcx,64
    sub rcx,r10
    shr rax,cl
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    jmp %%done
%%zero:
    xor eax,eax
%%done:
%endmacro

; JpegDecodeBlockBaseline(rcx=composant, rdx=bx, r8=by) -> eax 1/0
; v19 registres : rbx=composant rsi=bloc rdi=quant r11=table AC r9d=k
; r13/r14/r15 = pos/bitbuf/bitcnt, etat sauve une fois en sortie.
JpegDecodeBlockBaseline:
    push rbp
    mov rbp,rsp
    push rbx
    push r13
    push r14
    push r15
    sub rsp,64
    mov rbx,rcx
    mov [rbp-48],rdx
    mov [rbp-56],r8
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    lea rsi,[rax+JPG_BLOCK]
    mov rdi,rax
    mov rax,[rbx+24]
    shl rax,7
    add rdi,rax
    add rdi,JPG_QUANT
    vpxor ymm0,ymm0,ymm0
    cmp qword [r12-128],8
    je .zskip              ; n=1 : seul DC lu, ecrase ci-dessous
    vmovdqu [rsi],ymm0
    vmovdqu [rsi+32],ymm0
    cmp qword [r12-128],4
    jae .zskip             ; n=2 : lignes 0-1
    vmovdqu [rsi+64],ymm0
    vmovdqu [rsi+96],ymm0
    cmp qword [r12-128],2
    jae .zskip             ; n=4 : lignes 0-3
    vmovdqu [rsi+128],ymm0
    vmovdqu [rsi+160],ymm0
    vmovdqu [rsi+192],ymm0
    vmovdqu [rsi+224],ymm0
.zskip:
    vzeroupper
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    ; table DC
    mov rax,[rbx+32]
    shl rax,12
    mov r11,[r12-32]
    mov r11,[r11+INF_WORKPTR]
    lea r11,[r11+rax+JPG_HDC]
    JPGR_HUFF
    cmp rax,-1
    je .fail
    cmp rax,15
    ja .fail
    mov r10,rax
    JPGR_RECEIVE
    JPG_EXTEND
    add [rbx+64],rax
    mov rax,[rbx+64]
    movzx ecx,word [rdi]
    imul rax,rcx
    mov [rsi],eax
    ; table AC une fois
    mov rax,[rbx+40]
    shl rax,12
    mov r11,[r12-32]
    mov r11,[r11+INF_WORKPTR]
    lea r11,[r11+rax+JPG_HAC]
    lea rax,[jpgZigzag]
    mov [rbp-64],rax
    mov r9d,1
    cmp qword [r12-128],1
    je .acloop
    lea rax,[jpgKeep2]
    cmp qword [r12-128],2
    je .keepset
    lea rax,[jpgKeep4]
    cmp qword [r12-128],4
    je .keepset
    lea rax,[jpgKeep8]
.keepset:
    mov [rbp-72],rax
.acloop2:
    cmp r9d,64
    jae .idct
    JPGR_HUFF
    cmp rax,-1
    je .fail
    mov edx,eax
    shr edx,4
    and eax,15
    test eax,eax
    jnz .acval2
    cmp edx,15
    jne .idct
    add r9d,16
    jmp .acloop2
.acval2:
    add r9d,edx
    cmp r9d,64
    jae .fail
    mov rcx,[rbp-72]
    cmp byte [rcx+r9],0
    je .acskip2
    mov r10d,eax
    JPGR_RECEIVE
    JPG_EXTEND
    mov rcx,[rbp-64]
    movzx ecx,byte [rcx+r9]
    movzx edx,word [rdi+rcx*2]
    imul rax,rdx
    mov [rsi+rcx*4],eax
    inc r9d
    jmp .acloop2
.acskip2:
    mov r10d,eax
    JPGR_ENSURE_VAR
    mov rcx,r10
    shl r14,cl
    sub r15,r10
    inc r9d
    jmp .acloop2
.acloop:
    cmp r9d,64
    jae .idct
    JPGR_HUFF
    cmp rax,-1
    je .fail
    mov edx,eax
    shr edx,4
    and eax,15
    test eax,eax
    jnz .acval
    cmp edx,15
    jne .idct
    add r9d,16
    jmp .acloop
.acval:
    add r9d,edx
    cmp r9d,64
    jae .fail
    mov r10d,eax
    JPGR_RECEIVE
    JPG_EXTEND
    mov rcx,[rbp-64]
    movzx ecx,byte [rcx+r9]
    movzx edx,word [rdi+rcx*2]
    imul rax,rdx
    mov [rsi+rcx*4],eax
    inc r9d
    jmp .acloop
.idct:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    mov rcx,rbx
    mov rdx,[rbp-48]
    mov r8,[rbp-56]
    mov r9,rsi
    xor r10d,r10d                  ; ancien chemin : int64 exact
    call JpegIdctBlock
    mov eax,1
    jmp .out
.fail:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    xor eax,eax
.out:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbx
    pop rbp
    ret

; JpegCoeffPtr(rcx=composant, rdx=bx, r8=by) -> rax int16[64]
JpegCoeffPtr:
    mov rax,[rcx+104]              ; planeBlocksX
    imul rax,r8
    add rax,rdx
    push rcx                       ; v42 : stride compact coin garde
    mov rcx,[r12-128]
    lea rdx,[jpgDenomCoeffBytes]
    mov ecx,[rdx+rcx*4]
    imul rax,rcx
    pop rcx
    add rax,[rcx+96]
    ret

; JpegBlockDC(rcx=composant, rdx=bx, r8=by) progressif Ss=0 -> eax 1/0
JpegBlockDC:
    push rbp
    mov rbp,rsp
    push r13
    push r14
    push r15
    sub rsp,64
    mov [rbp-40],rcx
    mov rdx,rdx
    call JpegCoeffPtr
    mov [rbp-48],rax
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    cmp qword [r12-184],0          ; Ah
    jne .refine
    mov rax,[rbp-40]
    mov rax,[rax+32]
    shl rax,12
    mov r11,[r12-32]
    mov r11,[r11+INF_WORKPTR]
    lea r11,[r11+rax+JPG_HDC]
    JPGR_HUFF
    cmp rax,-1
    je .fail
    cmp rax,15
    ja .fail
    mov r10,rax
    JPGR_RECEIVE
    JPG_EXTEND
    mov rcx,[r12-192]              ; Al
    shl rax,cl
    mov rcx,[rbp-40]
    add [rcx+64],rax
    mov rax,[rcx+64]
    mov rcx,[rbp-48]
    mov [rcx],ax
    jmp .ok
.refine:
    JPGR_ENSURE 1
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .ok
    mov rcx,[rbp-48]
    movsx eax,word [rcx]
    mov rdx,1
    mov ecx,[r12-192]
    shl rdx,cl
    or rax,rdx
    mov rcx,[rbp-48]
    mov [rcx],ax
    mov rcx,[rbp-40]
    mov [rcx+64],rax
.ok:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    mov eax,1
    jmp .out
.fail:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    xor eax,eax
.out:
    add rsp,64
    pop r15
    pop r14
    pop r13
    pop rbp
    ret

; JpegRefineCoeff(rcx=coeffPtr, rdx=k zigzag) : bit de raffinement AC
JpegRefineCoeff:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    lea rcx,[jpgZigzag]
    movzx eax,byte [rcx+rdx]
    mov [rbp-24],rax
    mov rcx,[rbp-8]
    movsx eax,word [rcx+rax*2]
    test eax,eax
    jz .done
    mov [rbp-32],rax
    mov ecx,1
    call JpegReceive
    test eax,eax
    jz .done
    mov rax,1
    mov ecx,[r12-192]
    shl rax,cl
    mov [rbp-40],rax               ; p1
    mov rax,[rbp-32]
    and rax,[rbp-40]
    jnz .done
    cmp qword [rbp-32],0
    jge .pos
    mov rax,[rbp-40]
    sub [rbp-32],rax
    jmp .store
.pos:
    mov rax,[rbp-40]
    add [rbp-32],rax
.store:
    mov rcx,[rbp-8]
    mov rax,[rbp-24]
    mov rdx,[rbp-32]
    mov [rcx+rax*2],dx
.done:
    leave
    ret

; JpegBlockAC(rcx=composant, rdx=bx, r8=by) progressif Ss>0 -> eax 1/0
; -168 Ss -176 Se -184 Ah -192 Al -216 eobrun (cadre JPEG)
JpegBlockAC:
    push rbp
    mov rbp,rsp
    push rbx
    push r13
    push r14
    push r15
    sub rsp,216
    mov [rbp-48],rcx
    mov [rbp-56],rdx
    mov [rbp-64],r8
    call JpegCoeffPtr
    mov [rbp-72],rax
    cmp qword [r12-184],0
    jne .refine
    ; ---- AC premier v19 registres : rbx=composant rsi=coeff r9d=k
    cmp qword [r12-216],0
    je .first
    dec qword [r12-216]
    jmp .ok
.first:
    mov rbx,[rbp-48]
    mov rsi,[rbp-72]
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    mov rax,[rbx+40]
    shl rax,12
    mov r11,[r12-32]
    mov r11,[r11+INF_WORKPTR]
    lea r11,[r11+rax+JPG_HAC]
    lea rax,[jpgZigzag]
    mov [rbp-80],rax
    mov r9,[r12-168]
.floop:
    cmp r9,[r12-176]
    ja .fok
    JPGR_HUFF
    cmp rax,-1
    je .ffail
    mov edx,eax
    shr edx,4
    and eax,15
    test eax,eax
    jnz .fval
    cmp edx,15
    je .fzrl
    mov eax,1
    mov ecx,edx
    shl rax,cl
    mov [r12-216],rax
    test edx,edx
    je .feob
    mov r10d,edx
    JPGR_RECEIVE
    add [r12-216],rax
.feob:
    dec qword [r12-216]
    jmp .fok
.fzrl:
    add r9,16
    jmp .floop
.fval:
    mov r8d,edx
    mov r10d,eax
    JPGR_RECEIVE
    JPG_EXTEND
    mov ecx,[r12-192]
    shl rax,cl
    add r9,r8
    cmp r9,[r12-176]
    ja .ffail
    mov rcx,[rbp-80]
    movzx ecx,byte [rcx+r9]
    mov [rsi+rcx*2],ax
    inc r9
    jmp .floop
.fok:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    jmp .ok
.ffail:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    jmp .fail
    ; ---- AC raffinement v34 registres : rsi=coeff r8=zigzag r9=k
    ; r13/r14/r15 = pos/bitbuf/bitcnt, aucun appel par coefficient
    ; (avant : JPG_HUFF memoire + call JpegRefineCoeff par k +
    ; call JpegReceive(1)/JpegFill par coefficient non nul).
    ; JPGR_ENSURE 1 avant le test non-nul : refill seul, aucun bit
    ; consomme si coefficient nul (pending conserve).
.refine:
    mov rsi,[rbp-72]
    lea r8,[jpgZigzag]
    mov r13,[r12-40]
    mov r14,[r12-48]
    mov r15,[r12-56]
    mov eax,1
    mov ecx,[r12-192]
    shl rax,cl
    mov [rbp-160],rax              ; p1 = 1<<Al
    cmp qword [r12-216],0
    je .rscan
    mov r9,[r12-168]
.rall:
    cmp r9,[r12-176]
    ja .ralldone
    JPGR_ENSURE 1
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    test ecx,ecx
    jz .rallnext
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .rallnext
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    mov rdx,[rbp-160]
    test rcx,rdx
    jnz .rallnext
    test ecx,ecx
    jns .rallpos
    sub rcx,rdx
    jmp .rallstore
.rallpos:
    add rcx,rdx
.rallstore:
    mov [rsi+rax*2],cx
.rallnext:
    inc r9
    jmp .rall
.ralldone:
    dec qword [r12-216]
    jmp .rok
.rscan:
    mov r9,[r12-168]               ; k
    mov rax,[rbp-48]
    mov rax,[rax+40]
    shl rax,12
    mov r11,[r12-32]
    mov r11,[r11+INF_WORKPTR]
    lea r11,[r11+rax+JPG_HAC]
.rloop:
    cmp r9,[r12-176]
    ja .rok
    JPGR_HUFF
    cmp rax,-1
    je .rfail
    mov edx,eax
    shr edx,4
    and eax,15
    test eax,eax
    jnz .rval
    cmp edx,15
    je .rzrl
    mov eax,1
    mov ecx,edx
    shl rax,cl
    mov [r12-216],rax
    test edx,edx
    je .reob
    mov r10d,edx
    JPGR_RECEIVE
    add [r12-216],rax
.reob:
    jmp .rremain
.rzrl:
    mov qword [rbp-112],16
.rzloop:
    cmp qword [rbp-112],0
    je .rloop
    cmp r9,[r12-176]
    ja .rok
    JPGR_ENSURE 1
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    test ecx,ecx
    jz .rznext
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .rznext2
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    mov rdx,[rbp-160]
    test rcx,rdx
    jnz .rznext2
    test ecx,ecx
    jns .rzpos
    sub rcx,rdx
    jmp .rzstore
.rzpos:
    add rcx,rdx
.rzstore:
    mov [rsi+rax*2],cx
.rznext2:
    inc r9
    jmp .rzloop
.rznext:
    dec qword [rbp-112]
    inc r9
    jmp .rzloop
.rval:
    cmp eax,1
    jne .rfail
    mov [rbp-96],rdx               ; r (zeros a sauter)
    JPGR_ENSURE 1
    mov rax,r14
    shr rax,63
    shl r14,1
    dec r15
    mov [rbp-136],rax              ; bit signe
    mov rax,[rbp-160]
    mov [rbp-120],rax              ; nouvelle valeur = +/-p1
.rplace:
    mov rax,[rbp-96]
    mov [rbp-112],rax
.rploop:
    cmp r9,[r12-176]
    ja .rok
    JPGR_ENSURE 1
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    test ecx,ecx
    jnz .rprefine
    cmp qword [rbp-112],0
    je .rpstore
    dec qword [rbp-112]
    inc r9
    jmp .rploop
.rprefine:
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .rpnext
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    mov rdx,[rbp-160]
    test rcx,rdx
    jnz .rpnext
    test ecx,ecx
    jns .rppos2
    sub rcx,rdx
    jmp .rpstore2
.rppos2:
    add rcx,rdx
.rpstore2:
    mov [rsi+rax*2],cx
.rpnext:
    inc r9
    jmp .rploop
.rpstore:
    cmp qword [rbp-136],0
    jnz .rppos
    neg qword [rbp-120]
.rppos:
    movzx eax,byte [r8+r9]
    mov rdx,[rbp-120]
    mov [rsi+rax*2],dx
    inc r9
    jmp .rloop
.rremain:
    cmp r9,[r12-176]
    ja .rremaindone
    JPGR_ENSURE 1
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    test ecx,ecx
    jz .rremnext
    mov rax,r14
    shl r14,1
    dec r15
    test rax,rax
    jns .rremnext
    movzx eax,byte [r8+r9]
    movsx ecx,word [rsi+rax*2]
    mov rdx,[rbp-160]
    test rcx,rdx
    jnz .rremnext
    test ecx,ecx
    jns .rrempos
    sub rcx,rdx
    jmp .rremstore
.rrempos:
    add rcx,rdx
.rremstore:
    mov [rsi+rax*2],cx
.rremnext:
    inc r9
    jmp .rremain
.rremaindone:
    dec qword [r12-216]
.rok:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    jmp .ok
.rfail:
    mov [r12-40],r13
    mov [r12-48],r14
    mov [r12-56],r15
    jmp .fail
.ok:
    mov eax,1
    jmp .out
.fail:
    xor eax,eax
.out:
    add rsp,216
    pop r15
    pop r14
    pop r13
    pop rbx
    pop rbp
    ret

; JpegRestart -> eax 1/0 : consomme le marqueur RST, reset predictions
JpegRestart:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov qword [r12-48],0
    mov qword [r12-56],0
    cmp qword [r12-64],0
    je .read
    mov rax,[r12-64]
    mov qword [r12-64],0
    cmp rax,0xD0
    jb .fail
    cmp rax,0xD7
    ja .fail
    jmp .reset
.read:
    mov rax,[r12-40]
    cmp rax,[r12-16]
    jae .fail
    mov rcx,[r12-8]
    movzx eax,byte [rcx+rax]
    inc qword [r12-40]
    cmp eax,0xFF
    jne .read
    mov rax,[r12-40]
    cmp rax,[r12-16]
    jae .fail
    mov rcx,[r12-8]
    movzx eax,byte [rcx+rax]
    cmp eax,0xFF
    je .read
    cmp eax,0
    je .read
    inc qword [r12-40]
    cmp eax,0xD0
    jb .fail
    cmp eax,0xD7
    ja .fail
.reset:
    mov qword [r12-216],0
    xor r10d,r10d
.resetloop:
    cmp r10,[r12-88]
    jae .ok
    mov rcx,r10
    mov [rbp-8],r10
    call JpegCompPtr
    mov qword [rax+64],0
    mov r10,[rbp-8]
    inc r10
    jmp .resetloop
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; JpegDecodeOneBlock(rcx=composant, rdx=bx, r8=by) dispatch selon scan
JpegDecodeOneBlock:
    cmp qword [r12-96],0           ; progressif ?
    je JpegDecodeBlockBaseline
    cmp qword [r12-168],0          ; Ss
    je JpegBlockDC
    jmp JpegBlockAC

; JpegDecodeScan -> eax 1/0
; cadre JPEG : -88 ncomp -96 progressif -104 restartInterval
;  -160 scanNcomp -264.. scanCompIdx[4] -320 mcuX -328 mcuY
JpegDecodeScan:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov qword [r12-216],0
    xor r10d,r10d
.resetpred:
    cmp r10,[r12-88]
    jae .preddone
    mov rcx,r10
    mov [rbp-8],r10
    call JpegCompPtr
    mov qword [rax+64],0
    mov r10,[rbp-8]
    inc r10
    jmp .resetpred
.preddone:
    mov rax,[r12-104]
    mov [rbp-16],rax               ; compte a rebours restart
    mov qword [rbp-24],0           ; unites decodees (MCU ou blocs)
    cmp qword [r12-160],1
    je .single
    ; ---- entrelace MCU
    mov qword [rbp-32],0           ; my
.myloop:
    mov rax,[rbp-32]
    cmp rax,[r12-328]
    jae .done
    mov qword [rbp-40],0           ; mx
.mxloop:
    mov rax,[rbp-40]
    cmp rax,[r12-320]
    jae .mxdone
    call .restartcheck
    test eax,eax
    jz .fail
    mov qword [rbp-48],0           ; index scan
.comploop:
    mov rax,[rbp-48]
    cmp rax,[r12-160]
    jae .compdone
    lea rcx,[r12-264]
    mov rcx,[rcx+rax*8]
    call JpegCompPtr
    mov [rbp-56],rax               ; composant
    mov qword [rbp-64],0           ; v
.vloop:
    mov rax,[rbp-56]
    mov rax,[rax+16]
    cmp [rbp-64],rax
    jae .vdone
    mov qword [rbp-72],0           ; h
.hloop:
    mov rax,[rbp-56]
    mov rax,[rax+8]
    cmp [rbp-72],rax
    jae .hdone
    mov rax,[rbp-56]
    mov rax,[rax+8]
    imul rax,[rbp-40]
    add rax,[rbp-72]
    mov [rbp-80],rax               ; bx
    mov rax,[rbp-56]
    mov rax,[rax+16]
    imul rax,[rbp-32]
    add rax,[rbp-64]
    mov [rbp-88],rax               ; by
    mov rax,[r12-32]              ; budget central par bloc (scans x
    mov rcx,rax                   ; blocs = amplification bornee)
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rcx,[rbp-56]
    mov rdx,[rbp-80]
    mov r8,[rbp-88]
    call JpegDecodeOneBlock
    test eax,eax
    jz .fail
    inc qword [rbp-72]
    jmp .hloop
.hdone:
    inc qword [rbp-64]
    jmp .vloop
.vdone:
    inc qword [rbp-48]
    jmp .comploop
.compdone:
    inc qword [rbp-24]
    cmp qword [r12-104],0
    je .norst1
    dec qword [rbp-16]
.norst1:
    inc qword [rbp-40]
    jmp .mxloop
.mxdone:
    inc qword [rbp-32]
    jmp .myloop
    ; ---- composant unique, blocs en raster
.single:
    lea rcx,[r12-264]
    mov rcx,[rcx]
    call JpegCompPtr
    mov [rbp-56],rax
    mov qword [rbp-88],0           ; by
.syloop:
    mov rax,[rbp-56]
    mov rax,[rax+56]
    cmp [rbp-88],rax
    jae .done
    mov qword [rbp-80],0           ; bx
.sxloop:
    mov rax,[rbp-56]
    mov rax,[rax+48]
    cmp [rbp-80],rax
    jae .sxdone
    call .restartcheck
    test eax,eax
    jz .fail
    mov rcx,[r12-32]
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rcx,[rbp-56]
    mov rdx,[rbp-80]
    mov r8,[rbp-88]
    call JpegDecodeOneBlock
    test eax,eax
    jz .fail
    inc qword [rbp-24]
    cmp qword [r12-104],0
    je .norst2
    dec qword [rbp-16]
.norst2:
    inc qword [rbp-80]
    jmp .sxloop
.sxdone:
    inc qword [rbp-88]
    jmp .syloop
.done:
    ; fin de scan : abandonner les bits, marqueur en attente conserve
    mov qword [r12-48],0
    mov qword [r12-56],0
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret
.restartcheck:
    cmp qword [r12-104],0
    je .rcok
    cmp qword [rbp-24],0
    je .rcok
    cmp qword [rbp-16],0
    jne .rcok
    call JpegRestart
    test eax,eax
    jz .rcfail
    mov rax,[r12-104]
    mov [rbp-16],rax
.rcok:
    mov eax,1
    ret
.rcfail:
    xor eax,eax
    ret

; DecodeJpegNative
; cadre : -8 buf -16 len -24 thumb -32 info -40 pos -48 bitbuf -56 bitcnt
;  -64 pending -72 srcW -80 srcH -88 ncomp -96 progressif -104 restartInt
;  -112 Hmax -120 Vmax -128 denom -136 outW -144 outH -152 adobeTransform
;  -160 scanNcomp -168 Ss -176 Se -184 Ah -192 Al -216 eobrun
;  -264 scanCompIdx[4] -296 sofDone -304 scanDone -320 mcuX -328 mcuY
DecodeJpegNative:
    push rbp
    mov rbp,rsp
    sub rsp,1024
    ; registres preserves Win64 (locaux <= -720, shadow -1024..-993) :
    ; avant, push r12 ecrase par [rbp-8]=buf, rsi/rdi non sauves
    mov [rbp-728],r12
    mov [rbp-736],rbx
    mov [rbp-744],rdi
    mov [rbp-752],rsi
    mov [rbp-760],r13
    mov [rbp-768],r14
    mov [rbp-776],r15
    mov r12,rbp
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov qword [rbp-40],0
    mov qword [rbp-48],0
    mov qword [rbp-56],0
    mov qword [rbp-64],0
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    mov qword [rbp-152],-1
    mov qword [rbp-216],0
    mov qword [rbp-296],0
    mov qword [rbp-304],0
    mov qword [rbp-312],0           ; v23 compteur scans SOS
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-8]               ; buf (rcx ecrase par l'appel)
    mov rdx,[rbp-16]              ; len
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],18  ; marqueur/EOI sans scan
    cmp rdx,4
    jb .fail
    cmp word [rcx],0xD8FF
    jne .fail
    mov qword [rbp-40],2
.markerloop:
    cmp qword [rbp-64],0
    je .readmarker
    mov rax,[rbp-64]
    mov qword [rbp-64],0
    mov [rbp-336],rax
    jmp .havemarker
.readmarker:
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail18                    ; EOF avant marqueur/EOI
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-40]
    cmp eax,0xFF
    jne .readmarker
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail18
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,0xFF
    je .readmarker
    cmp eax,0
    je .readmarker
    inc qword [rbp-40]
    mov [rbp-336],rax
.havemarker:
    mov rcx,[rbp-32]              ; budget central : segments repetes
    mov edx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rax,[rbp-32]              ; diag : pos + marqueur + scans
    mov rcx,[rbp-40]
    mov [rax+INF_DIAG0],rcx
    mov rcx,[rbp-336]
    mov [rax+INF_DIAG1],rcx
    mov rax,[rbp-336]
    cmp rax,0xD9
    je .eoi
    cmp rax,0x01
    je .markerloop
    cmp rax,0xD0
    jb .segment
    cmp rax,0xD8
    jbe .markerloop
.segment:
    mov rax,[rbp-40]
    add rax,2
    cmp rax,[rbp-16]
    ja .fail19                     ; segment tronque
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    mov [rbp-344],rax              ; longueur segment
    cmp rax,2
    jb .fail19
    mov rax,[rbp-40]
    add rax,[rbp-344]
    cmp rax,[rbp-16]
    ja .fail19                     ; segment declare hors fichier
    mov [rbp-352],rax              ; fin segment
    mov rax,[rbp-40]
    add rax,2
    mov [rbp-360],rax              ; debut donnees
    mov rax,[rbp-336]
    cmp rax,0xDB
    je .dqt
    cmp rax,0xC4
    je .dht
    cmp rax,0xDD
    je .dri
    cmp rax,0xC0
    je .sofbase
    cmp rax,0xC1
    je .sofbase
    cmp rax,0xC2
    je .sofprog
    cmp rax,0xDA
    je .sos
    cmp rax,0xEE
    je .app14
    ; SOF non supportes : C3 lossless, C5-C7 hierarchique differentiel,
    ; C8 JPG reserve, C9-CB arithmetique, CC DAC, CD-CF hierarchique
    ; arithmetique. Avant : segment saute puis SOS sans SOF = refus
    ; detail=0 src=0x0 indistinguable. Maintenant designe (detail 20,
    ; marqueur/precision/ncomp/dims dans detail+src).
    cmp rax,0xC3
    jb .skipseg0
    cmp rax,0xCF
    jbe .sofunsupported
.skipseg0:
    ; autres segments (APPn, COM, DNL...) : sauter
    mov rax,[rbp-352]
    mov [rbp-40],rax
    jmp .markerloop
.sofunsupported:
    ; contexte detail : 20 | precision<<8 | ncomp<<16 | marqueur<<24
    mov rax,[rbp-336]
    shl eax,24
    or eax,20
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    cmp qword [rbp-344],8
    jb .fail                       ; segment trop court pour le contexte
    mov rcx,[rbp-8]
    add rcx,[rbp-360]              ; debut donnees SOF
    movzx eax,byte [rcx]           ; precision (8/12/16...)
    shl eax,8
    mov rdx,[rbp-32]
    or [rdx+INF_DETAIL],eax
    movzx eax,byte [rcx+5]         ; ncomp
    shl eax,16
    or [rdx+INF_DETAIL],eax
    movzx eax,byte [rcx+1]         ; hauteur BE
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    mov rdx,[rbp-32]
    mov [rdx+INF_SRCH],eax
    movzx eax,byte [rcx+3]         ; largeur BE
    shl eax,8
    movzx edx,byte [rcx+4]
    or eax,edx
    mov rdx,[rbp-32]
    mov [rdx+INF_SRCW],eax
    jmp .fail
.app14:
    cmp qword [rbp-344],14
    jb .skipseg
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    cmp dword [rcx],0x626F6441     ; "Adob"
    jne .skipseg
    cmp byte [rcx+4],'e'
    jne .skipseg
    movzx eax,byte [rcx+11]
    mov [rbp-152],rax
.skipseg:
    mov rax,[rbp-352]
    mov [rbp-40],rax
    jmp .markerloop
.dri:
    cmp qword [rbp-344],4
    jb .fail19
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    mov [rbp-104],rax
    jmp .skipseg
.dqt:
    mov rax,[rbp-360]
    mov [rbp-368],rax
.dqtloop:
    mov rax,[rbp-368]
    cmp rax,[rbp-352]
    jae .skipseg
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-368]
    mov [rbp-376],rax
    shr rax,4
    mov [rbp-384],rax              ; precision
    mov rax,[rbp-376]
    and eax,15
    cmp eax,3
    ja .fail22
    mov [rbp-392],rax              ; tq
    xor r10d,r10d
.dqtvals:
    cmp r10d,64
    jae .dqtloop
    mov [rbp-400],r10
    cmp qword [rbp-384],0
    jne .dqt16
    mov rax,[rbp-368]
    cmp rax,[rbp-352]
    jae .fail22
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-368]
    jmp .dqtstore
.dqt16:
    mov rax,[rbp-368]
    add rax,2
    cmp rax,[rbp-352]
    ja .fail22
    mov rcx,[rbp-8]
    add rcx,[rbp-368]
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-368],2
.dqtstore:
    mov [rbp-408],rax
    lea rcx,[jpgZigzag]
    mov rax,[rbp-400]
    movzx eax,byte [rcx+rax]
    mov rcx,[rbp-392]
    shl rcx,6
    add rcx,rax
    mov rdx,[rbp-32]
    mov rdx,[rdx+INF_WORKPTR]
    mov rax,[rbp-408]
    mov [rdx+rcx*2+JPG_QUANT],ax
    mov r10,[rbp-400]
    inc r10
    jmp .dqtvals
.dht:
    mov rax,[rbp-360]
    mov [rbp-368],rax
.dhtloop:
    mov rax,[rbp-368]
    cmp rax,[rbp-352]
    jae .skipseg
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-368]
    mov [rbp-376],rax
    shr rax,4
    mov [rbp-384],rax              ; classe
    cmp rax,1
    ja .fail22
    mov rax,[rbp-376]
    and eax,15
    cmp eax,3
    ja .fail22
    mov [rbp-392],rax              ; id
    mov rax,[rbp-368]
    add rax,16
    cmp rax,[rbp-352]
    ja .fail22
    mov rcx,[rbp-8]
    add rcx,[rbp-368]
    mov [rbp-400],rcx              ; counts ptr
    xor r10d,r10d
    xor edx,edx
.dhtsum:
    cmp r10d,16
    jae .dhtsumdone
    movzx eax,byte [rcx+r10]
    add rdx,rax
    inc r10d
    jmp .dhtsum
.dhtsumdone:
    mov [rbp-408],rdx
    cmp rdx,256
    ja .fail22
    add qword [rbp-368],16
    mov rax,[rbp-368]
    add rax,rdx
    cmp rax,[rbp-352]
    ja .fail22
    mov rcx,[rbp-8]
    add rcx,[rbp-368]
    mov [rbp-416],rcx              ; symbols ptr
    mov rax,[rbp-392]
    imul rax,4096
    mov rcx,[rbp-32]
    mov rcx,[rcx+INF_WORKPTR]
    cmp qword [rbp-384],0
    jne .dhtac
    lea rcx,[rcx+rax+JPG_HDC]
    jmp .dhtbuild
.dhtac:
    lea rcx,[rcx+rax+JPG_HAC]
.dhtbuild:
    mov rdx,[rbp-400]
    mov r8,[rbp-416]
    call JpegHuffBuild
    test eax,eax
    jz .fail22                     ; Kraft DHT viole (v32)
    mov rcx,[rbp-32]
    mov edx,16384
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rax,[rbp-408]
    add [rbp-368],rax
    jmp .dhtloop
.sofprog:
    mov qword [rbp-96],1
.sofbase:
    cmp qword [rbp-296],0
    jne .fail20                    ; second SOF
    cmp qword [rbp-344],8
    jb .fail20                     ; SOF court
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    movzx eax,byte [rcx+1]
    shl eax,8
    movzx edx,byte [rcx+2]
    or eax,edx
    mov [rbp-80],rax               ; hauteur
    movzx eax,byte [rcx+3]
    shl eax,8
    movzx edx,byte [rcx+4]
    or eax,edx
    mov [rbp-72],rax               ; largeur
    movzx eax,byte [rcx+5]
    mov [rbp-88],rax
    ; contexte detail + src des SOF (echec suivant designe) :
    ; detail = sous-code | precision<<8 | ncomp<<16 | marqueur<<24
    mov rax,[rbp-336]
    shl eax,24
    mov rdx,[rbp-88]
    shl edx,16
    or eax,edx
    movzx edx,byte [rcx]
    shl edx,8
    or eax,edx
    or eax,21
    mov rdx,[rbp-32]
    mov [rdx+INF_DETAIL],eax
    mov eax,[rbp-72]
    mov [rdx+INF_SRCW],eax
    mov eax,[rbp-80]
    mov [rdx+INF_SRCH],eax
    cmp byte [rcx],8
    jne .fail20                    ; precision !=8 (12/16 bits)
    cmp qword [rbp-72],0
    je .fail21
    cmp qword [rbp-80],0
    je .fail21
    cmp qword [rbp-72],32768
    ja .fail21
    cmp qword [rbp-80],32768
    ja .fail21
    mov rax,[rbp-72]
    imul rax,[rbp-80]
    cmp rax,67108864                ; plafond 64 Mpx
    ja .fail21
    cmp qword [rbp-88],1
    jb .fail21
    cmp qword [rbp-88],4
    ja .fail21                     ; ncomp hors 1..4
    mov rax,[rbp-88]
    lea rax,[rax*2+rax]
    add rax,8
    cmp rax,[rbp-344]
    ja .fail20                     ; SOF court pour ncomp
    mov qword [rbp-112],1
    mov qword [rbp-120],1
    xor r10d,r10d
.sofcomp:
    cmp r10,[rbp-88]
    jae .sofcompdone
    mov [rbp-368],r10
    mov rcx,r10
    call JpegCompPtr
    mov [rbp-376],rax
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    add rcx,6
    mov rax,[rbp-368]
    lea rax,[rax*2+rax]
    add rcx,rax
    movzx eax,byte [rcx]
    mov rdx,[rbp-376]
    mov [rdx],rax
    movzx eax,byte [rcx+1]
    mov [rbp-384],rax
    shr rax,4
    cmp rax,1
    jb .fail21
    cmp rax,4
    ja .fail21
    mov rdx,[rbp-376]
    mov [rdx+8],rax
    cmp rax,[rbp-112]
    jbe .hmaxok
    mov [rbp-112],rax
.hmaxok:
    mov rax,[rbp-384]
    and eax,15
    cmp rax,1
    jb .fail21
    cmp rax,4
    ja .fail21
    mov rdx,[rbp-376]
    mov [rdx+16],rax
    cmp rax,[rbp-120]
    jbe .vmaxok
    mov [rbp-120],rax
.vmaxok:
    movzx eax,byte [rcx+2]
    cmp eax,3
    ja .fail21
    mov rdx,[rbp-376]
    mov [rdx+24],rax
    mov qword [rdx+64],0
    mov r10,[rbp-368]
    inc r10
    jmp .sofcomp
.sofcompdone:
    jmp JpegSofAlloc
.sos:
    ; v23 anti-amplification : baseline = 1 seul scan, progressif
    ; plafond 64 scans. Sans ca, des SOS minimaux repetes redeco-
    ; dent toute l'image sur du bourrage JpegFill (bits 1 a EOF).
    inc qword [rbp-312]
    cmp qword [rbp-96],0
    jne .sosprogcap
    cmp qword [rbp-312],1
    ja .fail23
    jmp .soscapok
.sosprogcap:
    cmp qword [rbp-312],64
    ja .fail23
.soscapok:
    cmp qword [rbp-296],0
    je .fail23
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    movzx eax,byte [rcx]
    mov [rbp-160],rax
    cmp rax,1
    jb .fail23
    cmp rax,4
    ja .fail23
    mov rax,[rbp-160]
    shl rax,1
    add rax,6
    cmp rax,[rbp-344]
    ja .fail23
    xor r10d,r10d
.soscomp:
    cmp r10,[rbp-160]
    jae .soscompdone
    mov [rbp-368],r10
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    add rcx,1
    lea rax,[r10*2]
    add rcx,rax
    movzx eax,byte [rcx]
    mov [rbp-376],rax              ; id cherche
    movzx eax,byte [rcx+1]
    mov [rbp-384],rax
    ; trouver composant
    xor r11d,r11d
.findcomp:
    cmp r11,[rbp-88]
    jae .fail23
    mov rcx,r11
    mov [rbp-392],r11
    call JpegCompPtr
    mov rdx,[rbp-376]
    cmp [rax],rdx
    je .foundcomp
    mov r11,[rbp-392]
    inc r11
    jmp .findcomp
.foundcomp:
    mov [rbp-400],rax
    lea rcx,[rbp-264]
    mov rax,[rbp-368]
    mov rdx,[rbp-392]
    mov [rcx+rax*8],rdx
    mov rax,[rbp-384]
    shr rax,4
    cmp rax,3
    ja .fail23
    mov rcx,[rbp-400]
    mov [rcx+32],rax
    mov rax,[rbp-384]
    and eax,15
    cmp eax,3
    ja .fail23
    mov rcx,[rbp-400]
    mov [rcx+40],rax
    mov r10,[rbp-368]
    inc r10
    jmp .soscomp
.soscompdone:
    mov rcx,[rbp-8]
    add rcx,[rbp-360]
    mov rax,[rbp-160]
    shl rax,1
    add rcx,rax
    movzx eax,byte [rcx+1]
    mov [rbp-168],rax
    movzx eax,byte [rcx+2]
    mov [rbp-176],rax
    movzx eax,byte [rcx+3]
    mov [rbp-384],rax
    shr rax,4
    mov [rbp-184],rax
    mov rax,[rbp-384]
    and eax,15
    mov [rbp-192],rax
    cmp qword [rbp-96],0
    je .sosbase
    cmp qword [rbp-168],63
    ja .fail23
    mov rax,[rbp-168]
    cmp rax,[rbp-176]
    ja .fail23
    cmp qword [rbp-176],63
    ja .fail23
    cmp qword [rbp-168],0
    je .sosdecode
    cmp qword [rbp-160],1
    jne .fail23
    jmp .sosdecode
.sosbase:
    mov qword [rbp-168],0
    mov qword [rbp-176],63
    mov qword [rbp-184],0
    mov qword [rbp-192],0
.sosdecode:
    mov rax,[rbp-352]
    mov [rbp-40],rax
    mov qword [rbp-48],0
    mov qword [rbp-56],0
    mov qword [rbp-64],0
    ; v34 : denom 8 (n=1, seul DC utile) + progressif + Ss>=1 :
    ; aucun coefficient AC lu par la finition, et tout scan AC
    ; ulterieur (raffinement inclus, Ss>=1) est saute de meme :
    ; l'etat non-nul hors coin n'est jamais consulte. Sauter
    ; l'entropie par recherche du marqueur suivant (FF suivi de
    ; !=00,FF,D0-D7 ; FF00 bourrage, FFD0-D7 restart, FFFF pad).
    ; NE PAS generaliser a denom<8 sans pre-scan des SOS : un scan
    ; Ss>kmax saute casse les raffinements ulterieurs Ss<=kmax
    ; (placement selon l'etat non-nul hors coin) - mesure MAE.
    cmp qword [rbp-96],0
    je .sosnormal
    cmp qword [rbp-128],8
    jne .sosnormal
    cmp qword [rbp-168],1
    jb .sosnormal
    mov rcx,[rbp-32]
    mov rdx,[rbp-16]
    sub rdx,[rbp-40]
    shr rdx,4
    add rdx,64
    call BudgetCharge
    test eax,eax
    jz .fail24
.skipscan:                         ; v42 : recherche FF AVX2 32 o/iter
    mov rax,[rbp-40]
    mov rcx,[rbp-16]
    sub rcx,rax
    cmp rcx,32
    jb .skipvecdone
    mov rcx,[rbp-8]
    vmovdqu ymm0,[rcx+rax]
    vpcmpeqb ymm0,ymm0,[jpgFF32]
    vpmovmskb eax,ymm0
    test eax,eax
    jnz .skipfound
    add qword [rbp-40],32
    jmp .skipscan
.skipfound:
    tzcnt eax,eax
    add [rbp-40],rax
.skipvecdone:
    vzeroupper
.skipscalar:
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .skipdone
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],0xFF
    jne .skipnext
    lea rdx,[rax+1]
    cmp rdx,[rbp-16]
    jae .skipdone
    movzx edx,byte [rcx+rdx]
    cmp edx,0
    je .skip2
    cmp edx,0xFF
    je .skipnext
    cmp edx,0xD0
    jb .skipdone
    cmp edx,0xD7
    ja .skipdone
.skip2:
    add qword [rbp-40],2
    jmp .skipscan
.skipnext:
    inc qword [rbp-40]
    jmp .skipscan
.skipdone:
    jmp .markerloop
.sosnormal:
    call JpegDecodeScanV42         ; v42 (jpeg-perf-v42.inc)
    test eax,eax
    jz .fail24                     ; entropie scan
    mov qword [rbp-304],1
    jmp .markerloop
.eoi:
    cmp qword [rbp-304],0
    je .fail18                     ; EOI sans scan
    jmp JpegFinish
; v30 : apres au moins un scan decode, un echec ulterieur (EOF en
; recherche de marqueur sans EOI, segment APP13/FBMD tronque apres
; le dernier scan, entropie d'un scan progressif suivant tronquee)
; finit l'image partielle au lieu du placeholder. Log v29 :
; progressifs Facebook 2048x1536/1536x2048 detail 0xC2030812
; (marqueur/EOI sans scan alors que les scans etaient decodes) et
; 1511x2015 detail 0xC2030818 (entropie). Avant le premier scan,
; les refus detail 18-24 sont inchanges (baseline tronque inclus).
.fail18:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],18
    jmp .fail
.fail19:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],19
    jmp .fail
.fail20:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],20
    jmp .fail
.fail21:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],21
    jmp .fail
.fail22:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],22
    jmp .fail
.fail23:
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],23
    jmp .fail
.fail24:
    mov rax,[rbp-32]
    cmp byte [rax+INF_DETAIL],33
    je .fail                       ; budget : placeholder, pas de finition
    cmp qword [rbp-304],0
    jne JpegFinish
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],24
    jmp .fail
.fail25:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],25
    jmp .fail
.fail:
    xor eax,eax
    jmp .ret
.outsmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],16   ; outCap
    mov eax,2
    jmp .ret
.worksmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],17   ; workCap
    mov eax,3
    jmp .ret
.ret:
    mov r12,[rbp-728]
    mov rbx,[rbp-736]
    mov rdi,[rbp-744]
    mov rsi,[rbp-752]
    mov r13,[rbp-760]
    mov r14,[rbp-768]
    mov r15,[rbp-776]
    leave
    ret

; Suite DecodeJpegNative : choix echelle, allocation plans/coefficients
JpegSofAlloc:
    ; denominateur : plus grand parmi 8/4/2/1 gardant cote long >= thumb
    mov rax,[rbp-72]
    cmp rax,[rbp-80]
    jae .longok
    mov rax,[rbp-80]
.longok:
    mov [rbp-368],rax
    mov qword [rbp-128],1
    mov rax,[rbp-368]
    shr rax,1
    cmp rax,[rbp-24]
    jb .scaleok
    mov qword [rbp-128],2
    mov rax,[rbp-368]
    shr rax,2
    cmp rax,[rbp-24]
    jb .scaleok
    mov qword [rbp-128],4
    mov rax,[rbp-368]
    shr rax,3
    cmp rax,[rbp-24]
    jb .scaleok
    mov qword [rbp-128],8
.scaleok:
    mov rax,[rbp-72]
    add rax,[rbp-128]
    dec rax
    xor edx,edx
    div qword [rbp-128]
    mov [rbp-136],rax
    mov rax,[rbp-80]
    add rax,[rbp-128]
    dec rax
    xor edx,edx
    div qword [rbp-128]
    mov [rbp-144],rax
    mov rax,[rbp-32]
    mov edx,[rbp-72]
    mov [rax+INF_SRCW],edx
    mov edx,[rbp-80]
    mov [rax+INF_SRCH],edx
    mov edx,[rbp-136]
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-144]
    mov [rax+INF_OUTH],edx
    mov edx,[rbp-128]
    mov [rax+INF_SCALE],edx
    mov dword [rax+INF_FMT],'J'
    mov rax,[rbp-136]
    imul rax,[rbp-144]
    shl rax,2
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_OUTCAP]
    ja DecodeJpegNative.outsmall
    ; MCU counts
    mov rax,[rbp-112]
    shl rax,3
    mov [rbp-368],rax
    mov rax,[rbp-72]
    add rax,[rbp-368]
    dec rax
    xor edx,edx
    div qword [rbp-368]
    mov [rbp-320],rax
    mov rax,[rbp-120]
    shl rax,3
    mov [rbp-368],rax
    mov rax,[rbp-80]
    add rax,[rbp-368]
    dec rax
    xor edx,edx
    div qword [rbp-368]
    mov [rbp-328],rax
    ; tailles par composant, total work
    mov qword [rbp-376],JPG_PLANES
    xor r10d,r10d
.sizeloop:
    cmp r10,[rbp-88]
    jae .sizedone
    mov [rbp-384],r10
    mov rcx,r10
    call JpegCompPtr
    mov [rbp-392],rax
    ; compW = ceil(srcW*h/Hmax), blocksX=ceil(compW/8)
    mov rax,[rbp-72]
    mov rcx,[rbp-392]
    imul rax,[rcx+8]
    add rax,[rbp-112]
    dec rax
    xor edx,edx
    div qword [rbp-112]
    add rax,7
    shr rax,3
    mov rcx,[rbp-392]
    mov [rcx+48],rax
    mov rax,[rbp-80]
    imul rax,[rcx+16]
    add rax,[rbp-120]
    dec rax
    xor edx,edx
    div qword [rbp-120]
    add rax,7
    shr rax,3
    mov rcx,[rbp-392]
    mov [rcx+56],rax
    mov rax,[rbp-320]
    imul rax,[rcx+8]
    mov [rcx+104],rax
    mov rax,[rbp-328]
    imul rax,[rcx+16]
    mov [rcx+112],rax
    mov rax,8
    xor edx,edx
    div qword [rbp-128]
    mov [rbp-400],rax              ; n
    mov rcx,[rbp-392]
    mov rax,[rcx+104]
    imul rax,[rbp-400]
    mov [rcx+80],rax
    mov rax,[rcx+112]
    imul rax,[rbp-400]
    mov [rcx+88],rax
    mov rax,[rcx+80]
    imul rax,[rcx+88]
    add [rbp-376],rax
    cmp qword [rbp-96],0
    je .sizeprogdone
    mov rax,[rcx+104]
    imul rax,[rcx+112]
    mov rdx,[rbp-128]              ; v42 : coefficients compacts
    lea r8,[jpgDenomCoeffBytes]
    mov edx,[r8+rdx*4]
    imul rax,rdx
    add [rbp-376],rax
    mov rax,[rcx+104]              ; v42 : plan masque non-nuls
    imul rax,[rcx+112]
    shl rax,3
    add [rbp-376],rax
.sizeprogdone:
    mov r10,[rbp-384]
    inc r10
    jmp .sizeloop
.sizedone:
    mov rax,[rbp-376]
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_WORKSIZE]
    jbe .workok
    mov [rcx+INF_WORKNEED],rax
    jmp DecodeJpegNative.worksmall
.workok:
    ; assigner pointeurs + zero plans/coefficients
    mov rax,[rbp-32]
    mov rax,[rax+INF_WORKPTR]
    add rax,JPG_PLANES
    mov [rbp-376],rax
    xor r10d,r10d
.assignloop:
    cmp r10,[rbp-88]
    jae .assigndone
    mov [rbp-384],r10
    mov rcx,r10
    call JpegCompPtr
    mov [rbp-392],rax
    mov qword [rax+144],0          ; v42 : masque absent par defaut
    mov rcx,[rbp-376]
    mov [rax+72],rcx
    mov rax,[rax+80]
    mov rcx,[rbp-392]
    imul rax,[rcx+88]
    mov [rbp-400],rax
    ; plan NON zero : IDCT ecrit chaque cellule (blocs x n = planeW/H)
    mov rax,[rbp-400]
    add [rbp-376],rax
    cmp qword [rbp-96],0
    je .assignnext
    mov rcx,[rbp-392]
    mov rax,[rbp-376]
    mov [rcx+96],rax
    mov rax,[rcx+104]
    imul rax,[rcx+112]
    mov rdx,[rbp-128]              ; v42 : coefficients compacts
    lea r8,[jpgDenomCoeffBytes]
    mov edx,[r8+rdx*4]
    imul rax,rdx
    mov [rbp-400],rax
    cmp qword [rbp-128],8
    nop                            ; v42 : plan compact, zero complet
    mov rdi,[rbp-376]
    mov rcx,rax
    xor eax,eax
    rep stosb
    jmp .coeffzeroed
.dczero:
    ; denom 8 : seul coeff[0] lu (finish1), scans AC sautes :
    ; zeroer le mot DC de chaque bloc, pas 128 o/bloc
    mov rdi,[rbp-376]
    mov rcx,rax
    shr rcx,7
.dczloop:
    test rcx,rcx
    jz .coeffzeroed
    mov word [rdi],0
    add rdi,128
    dec rcx
    jmp .dczloop
.coeffzeroed:
    mov rcx,[rbp-392]              ; v42 : plan masque apres coefficients
    mov rax,[rbp-376]
    add rax,[rbp-400]
    mov [rcx+144],rax
    mov rdi,rax
    mov rax,[rcx+104]
    imul rax,[rcx+112]
    shl rax,3
    mov [rbp-408],rax
    mov rcx,rax
    xor eax,eax
    rep stosb
    mov rax,[rbp-408]
    add [rbp-400],rax
    mov rax,[rbp-400]
    add [rbp-376],rax
.assignnext:
    ; pas d'echantillonnage conversion
    ; pas plan = h/Hmax, v/Vmax (independant du denominateur DCT)
    mov rcx,[rbp-392]
    mov rax,[rcx+8]
    shl rax,16
    xor edx,edx
    div qword [rbp-112]
    mov rcx,[rbp-392]
    mov [rcx+120],rax
    mov rax,[rcx+16]
    shl rax,16
    xor edx,edx
    div qword [rbp-120]
    mov rcx,[rbp-392]
    mov [rcx+128],rax
    mov r10,[rbp-384]
    inc r10
    jmp .assignloop
.assigndone:
    mov qword [rbp-296],1
    mov rax,[rbp-352]
    mov [rbp-40],rax
    jmp DecodeJpegNative.markerloop

; JPG_LOAD8 dest, sOffset, rowOffset, masque : 8 echantillons du
; composant (x=r13) expands en 8 int32 dans ymm dest. Lit exactement
; 8>>s octets (jamais hors plan, limite vectorielle precalculee).
%macro JPG_LOAD8 4
    mov rax,r13
    mov rcx,[rbp-%2]
    shr rax,cl
    add rax,[rbp-%3]
    cmp qword [rbp-%2],0
    jne %%dup
    vmovq xmm%1,[rax]
    jmp %%exp
%%dup:
    cmp qword [rbp-%2],1
    jne %%dup4
    vmovd xmm%1,[rax]
    jmp %%shuf
%%dup4:
    movzx eax,word [rax]
    vmovd xmm%1,eax
%%shuf:
    vpshufb xmm%1,xmm%1,%4
%%exp:
    vpmovzxbd ymm%1,xmm%1
%endmacro

; Suite DecodeJpegNative : IDCT progressif + conversion BGRA
    align 16
JpegFinish:
    cmp qword [rbp-96],0
    je .convert
    cmp qword [rbp-128],8
    jne .finprog
    ; v34 finish1 : n=1, plan[i] = clamp(((coeff0*quant0+4)>>3)+128)
    ; boucle directe par composant (avant : par bloc BudgetCharge +
    ; CoeffPtr + zero 256 o + dequant scalaire + call IDCT avec div)
    xor r10d,r10d
.f1comp:
    cmp r10,[rbp-88]
    jae .convert
    mov [rbp-368],r10
    mov rcx,r10
    call JpegCompPtr
    mov [rbp-376],rax
    mov rcx,[rbp-32]
    mov rdx,[rax+104]
    imul rdx,[rax+112]
    shr rdx,4
    add rdx,64
    call BudgetCharge
    test eax,eax
    jz DecodeJpegNative.fail
    mov rax,[rbp-376]
    mov rax,[rax+24]
    shl rax,7
    mov rcx,[r12-32]
    mov rcx,[rcx+INF_WORKPTR]
    movzx r8d,word [rcx+rax+JPG_QUANT]   ; quant DC
    mov rax,[rbp-376]
    mov rsi,[rax+96]               ; coeff
    mov rdi,[rax+72]               ; plan
    mov rcx,[rax+104]
    imul rcx,[rax+112]             ; blocs
.f1loop:
    test rcx,rcx
    jz .f1done
    movsx eax,word [rsi]
    imul eax,r8d
    add eax,4
    sar eax,3
    add eax,128
    xor edx,edx
    cmp eax,0
    cmovl eax,edx
    mov edx,255
    cmp eax,255
    cmovg eax,edx
    mov [rdi],al
    add rsi,2                      ; v42 : stride compact denom 8
    inc rdi
    dec rcx
    jmp .f1loop
.f1done:
    mov r10,[rbp-368]
    inc r10
    jmp .f1comp
    align 16
.finprog:
    xor r10d,r10d
.fincomp:
    cmp r10,[rbp-88]
    jae .convert
    mov [rbp-368],r10
    mov rcx,r10
    call JpegCompPtr
    mov [rbp-376],rax
    mov qword [rbp-384],0          ; by
.finby:
    mov rax,[rbp-376]
    mov rax,[rax+112]
    cmp [rbp-384],rax
    jae .finbydone
    mov qword [rbp-392],0          ; bx
    align 16
.finbx:
    mov rax,[rbp-376]
    mov rax,[rax+104]
    cmp [rbp-392],rax
    jae .finbxdone
    mov rcx,[rbp-32]
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz DecodeJpegNative.fail
    mov rcx,[rbp-376]
    mov rdx,[rbp-392]
    mov r8,[rbp-384]
    call JpegCoeffPtr
    mov [rbp-400],rax
    ; dequantiser seulement le coin n x n utile a l'IDCT reduite
    mov rax,[r12-32]
    mov rax,[rax+INF_WORKPTR]
    add rax,JPG_BLOCK
    mov [rbp-408],rax
    mov qword [rbp-440],0          ; drapeau |coeff dequantise|>=2048
    ; pas de zeroisation du bloc : la dequantisation ci-dessous ecrit
    ; tout le coin n x n, et l'IDCT ne lit que ce coin (n=8 : les 64,
    ; n=4/n=2 : coin au pas 8).
    mov rax,[rbp-128]
    lea rcx,[jpgDenomToN]
    mov eax,[rcx+rax*4]            ; v42 : n sans div par bloc
    mov [rbp-424],rax              ; n
    mov rax,[rbp-376]
    mov rax,[rax+24]
    shl rax,7
    mov rcx,[r12-32]
    mov rcx,[rcx+INF_WORKPTR]
    lea rcx,[rcx+rax+JPG_QUANT]
    mov [rbp-432],rcx              ; quant
    xor r10d,r10d                  ; y
    align 16
.deqy:
    cmp r10,[rbp-424]
    jae .deqdone
    xor r11d,r11d                  ; x
    align 16
.deqx:
    cmp r11,[rbp-424]
    jae .deqxdone
    mov rax,r10
    imul rax,[rbp-424]             ; v42 : slot compact y*n+x
    add rax,r11
    mov rcx,[rbp-400]
    movsx eax,word [rcx+rax*2]
    mov rcx,[rbp-432]
    mov rdx,r10
    shl rdx,3
    add rdx,r11
    movzx edx,word [rcx+rdx*2]
    imul rax,rdx
    mov rcx,[rbp-408]
    mov rdx,r10
    shl rdx,3
    add rdx,r11
    mov [rcx+rdx*4],eax
    add eax,2047                   ; garde IDCT int32 : coeff int16 et
    cmp eax,4094                   ; quant uint16, produit int32 exact
    jbe .deqok
    mov qword [rbp-440],1
.deqok:
    inc r11
    jmp .deqx
.deqxdone:
    inc r10
    jmp .deqy
.deqdone:
    ; mode IDCT : garde levee -> int64 ; sinon densite depuis le
    ; masque non-nuls du bloc (coin garde) : denom1 <=16/64,
    ; denom2 <=4/16 -> saut des nuls, sinon sans test.
    mov r10d,2
    cmp qword [rbp-440],0
    jne .finmode64
    mov rax,[rbp-376]
    mov rax,[rax+144]              ; plan masque
    test rax,rax
    jz .finhintok
    mov rcx,[rbp-384]              ; by
    mov rdx,[rbp-376]
    imul rcx,[rdx+104]             ; planeBlocksX
    add rcx,[rbp-392]              ; bx
    mov rax,[rax+rcx*8]            ; masque zigzag du bloc
    cmp qword [rbp-128],2
    jne .finhint1
    mov rcx,0x1063BFF              ; k du coin denom2 (jpgSlotD2>=0)
    and rax,rcx
    popcnt rax,rax
    cmp rax,4
    ja .finhintok
    mov r10d,1
    jmp .finhintok
.finhint1:
    popcnt rax,rax
    cmp rax,16
    ja .finhintok
    mov r10d,1
.finmode64:
    xor r10d,r10d
.finhintok:
    mov rcx,[rbp-376]
    mov rdx,[rbp-392]
    mov r8,[rbp-384]
    mov r9,[rbp-408]
    call JpegIdctBlock
    inc qword [rbp-392]
    jmp .finbx
.finbxdone:
    inc qword [rbp-384]
    jmp .finby
.finbydone:
    mov r10,[rbp-368]
    inc r10
    jmp .fincomp
.convert:
    ; v19 : mode couleur decide une fois, aucun appel par pixel,
    ; accumulateurs d'echantillonnage incrementaux, sortie en registres.
    push rbx
    push r13
    push r14
    push r15
    ; mode : 0 gris 1 RGB 2 YCbCr 3 YCCK 4 CMYK
    mov qword [rbp-632],2
    cmp qword [rbp-88],1
    je .modegray
    cmp qword [rbp-88],3
    je .mode3
    cmp qword [rbp-88],4
    je .mode4
    jmp .convfail
.modegray:
    mov qword [rbp-632],0
    jmp .precomp
.mode3:
    cmp qword [rbp-152],0
    je .modergb
    xor ecx,ecx
    call JpegCompPtr
    cmp qword [rax],'R'
    jne .precomp
    mov ecx,1
    call JpegCompPtr
    cmp qword [rax],'G'
    jne .precomp
    mov ecx,2
    call JpegCompPtr
    cmp qword [rax],'B'
    jne .precomp
.modergb:
    mov qword [rbp-632],1
    jmp .precomp
.mode4:
    cmp qword [rbp-152],2
    je .modeycck
    mov qword [rbp-632],4
    jmp .precomp
.modeycck:
    mov qword [rbp-632],3
.precomp:
    xor r10d,r10d
.preloop:
    cmp r10,[rbp-88]
    jae .predone
    mov [rbp-376],r10
    mov rcx,r10
    call JpegCompPtr
    lea rcx,[rbp-560]
    mov rdx,[rbp-376]
    mov [rcx+rdx*8],rax
    mov rcx,[rax+120]
    lea rdx,[rbp-592]
    mov rax,[rbp-376]
    mov [rdx+rax*8],rcx
    lea rcx,[rbp-560]
    mov rdx,[rbp-376]
    mov rax,[rcx+rdx*8]
    mov rcx,[rax+80]
    lea rdx,[rbp-624]
    mov rax,[rbp-376]
    mov [rdx+rax*8],rcx
    mov r10,[rbp-376]
    inc r10
    jmp .preloop
.predone:
    ; v20 : eligibilite conversion AVX2 8 pixels (modes gris/RGB/YCbCr).
    ; Pas d'echantillonnage admis : 65536 (s=0), 32768 (s=1), 16384
    ; (s=2), soit rapports h/Hmax de 1, 1/2, 1/4 (420/422/444/411...).
    ; [rbp-672]=limite x vectorielle (multiple de 8), [rbp-720..]=s[3].
    ; La limite garantit, pour chaque composant, index+octets lus
    ; <= planeW : aucun clamp scalaire contourne, aucune lecture hors
    ; plan ; le reste de ligne passe par la boucle scalaire v19.
    mov qword [rbp-672],0
    mov qword [rbp-720],0
    mov qword [rbp-712],0
    mov qword [rbp-704],0
    cmp qword [rbp-632],2
    ja .vecskip                    ; YCCK/CMYK : scalaire
    mov rax,[rbp-136]              ; outW
    mov [rbp-672],rax
    xor r10d,r10d                  ; composant i
.vecloop:
    cmp qword [rbp-632],0
    jne .vec3
    cmp r10,1
    jae .vecdone                   ; gris : 1 composant
    jmp .veccomp
.vec3:
    cmp r10,3
    jae .vecdone
.veccomp:
    lea rcx,[rbp-592]
    mov rax,[rcx+r10*8]            ; pas i
    xor edx,edx                    ; s
    cmp rax,65536
    je .vecsok
    mov edx,1
    cmp rax,32768
    je .vecsok
    mov edx,2
    cmp rax,16384
    je .vecsok
    mov qword [rbp-672],0          ; pas non admis (1/3, 2/3, 3/4...)
    jmp .vecskip
.vecsok:
    lea rcx,[rbp-720]
    mov [rcx+r10*8],rdx            ; s[i]
    lea rcx,[rbp-624]
    mov rax,[rcx+r10*8]            ; planeW i
    mov r8d,8                      ; octets lus = 8>>s
    mov rcx,rdx
    shr r8,cl                      ; 8>>s
    sub rax,r8
    js .vecinelig                  ; planeW < octets lus
    inc rax                        ; planeW-(8>>s)+1
    mov rcx,rdx
    shl rax,cl                     ; limite x pour ce composant
    cmp rax,[rbp-672]
    jae .vecnext
    mov [rbp-672],rax
.vecnext:
    inc r10
    jmp .vecloop
.vecinelig:
    mov qword [rbp-672],0
    jmp .vecskip
.vecdone:
    and qword [rbp-672],-8         ; groupes de 8 seulement
.vecskip:
    mov r14,[rbp-136]              ; outW
    mov r15,[rbp-632]              ; mode
    mov qword [rbp-368],0          ; y
.yloop:
    mov rcx,[rbp-32]
    mov rdx,[rbp-136]
    shr rdx,2
    add rdx,64
    call BudgetCharge
    test eax,eax
    jz .convfail
    mov rax,[rbp-368]
    cmp rax,[rbp-144]
    jae .alldone
    xor r10d,r10d
.rowptrs:
    cmp r10,[rbp-88]
    jae .rowdone
    lea rcx,[rbp-560]
    mov rax,[rcx+r10*8]
    mov [rbp-384],rax
    mov rax,[rbp-368]
    mov rcx,[rbp-384]
    imul rax,[rcx+128]
    shr rax,16
    cmp rax,[rcx+88]
    jb .cyok
    mov rax,[rcx+88]
    dec rax
.cyok:
    imul rax,[rcx+80]
    add rax,[rcx+72]
    lea rcx,[rbp-432]
    mov [rcx+r10*8],rax
    inc r10
    jmp .rowptrs
.rowdone:
    mov rax,[rbp-368]
    imul rax,r14
    mov rcx,[rbp-32]
    mov rbx,[rcx+INF_OUTPTR]
    lea rbx,[rbx+rax*4]
    mov qword [rbp-640],0
    mov qword [rbp-648],0
    mov qword [rbp-656],0
    mov qword [rbp-664],0
    xor r13d,r13d                  ; x
    ; v20 : conversion AVX2 par groupes de 8 pixels, puis fin de
    ; ligne scalaire (accumulateurs resynchronises en .vxdone).
    cmp qword [rbp-672],0
    je .xloop
    mov rax,[rbp-720]
    shl rax,4
    lea rcx,[jpgDupMask]
    vmovdqu xmm13,[rcx+rax]
    mov rax,[rbp-712]
    shl rax,4
    vmovdqu xmm14,[rcx+rax]
    mov rax,[rbp-704]
    shl rax,4
    vmovdqu xmm15,[rcx+rax]
    vpbroadcastd ymm9,[jpgAlphaD]
    vpxor ymm10,ymm10,ymm10
    vpbroadcastd ymm11,[jpgC255d]
    vpbroadcastd ymm12,[jpgC128d]
    vpbroadcastd ymm5,[jpgK91881]
    vpbroadcastd ymm6,[jpgK22554]
    vpbroadcastd ymm7,[jpgK46802]
    vpbroadcastd ymm8,[jpgK116130]
.vxloop:
    cmp r13,[rbp-672]
    jae .vxdone
    JPG_LOAD8 0,720,432,xmm13
    cmp r15,0
    je .vxgray
    JPG_LOAD8 1,712,424,xmm14
    JPG_LOAD8 2,704,416,xmm15
    cmp r15,1
    je .vxrgb
    ; YCbCr : memes formules entieres que le scalaire v19, en int32
    vpsubd ymm1,ymm1,ymm12         ; cb-128
    vpsubd ymm2,ymm2,ymm12         ; cr-128
    vpmulld ymm3,ymm2,ymm5
    vpsrad ymm3,ymm3,16
    vpaddd ymm3,ymm3,ymm0          ; R = Y + (cr*91881>>16)
    vpmulld ymm4,ymm1,ymm6
    vpmulld ymm2,ymm2,ymm7
    vpaddd ymm4,ymm4,ymm2
    vpsrad ymm4,ymm4,16
    vpsubd ymm4,ymm0,ymm4          ; G = Y - ((cb*22554+cr*46802)>>16)
    vpmulld ymm2,ymm1,ymm8
    vpsrad ymm2,ymm2,16
    vpaddd ymm2,ymm2,ymm0          ; B = Y + (cb*116130>>16)
    vpmaxsd ymm2,ymm2,ymm10
    vpminsd ymm2,ymm2,ymm11
    vpmaxsd ymm4,ymm4,ymm10
    vpminsd ymm4,ymm4,ymm11
    vpmaxsd ymm3,ymm3,ymm10
    vpminsd ymm3,ymm3,ymm11
    jmp .vxpack
.vxgray:
    vmovdqa ymm2,ymm0
    vmovdqa ymm4,ymm0
    vmovdqa ymm3,ymm0
    jmp .vxpack
.vxrgb:
    vmovdqa ymm4,ymm1              ; G
    vmovdqa ymm3,ymm0              ; R (B deja en ymm2)
.vxpack:
    vpslld ymm4,ymm4,8
    vpslld ymm3,ymm3,16
    vpor ymm2,ymm2,ymm4
    vpor ymm2,ymm2,ymm3
    vpor ymm2,ymm2,ymm9
    vmovdqu [rbx+r13*4],ymm2
    add r13,8
    jmp .vxloop
.vxdone:
    vzeroupper
    mov rax,r13
    imul rax,[rbp-592]
    mov [rbp-640],rax
    cmp r15,0
    je .xloop
    mov rax,r13
    imul rax,[rbp-584]
    mov [rbp-648],rax
    mov rax,r13
    imul rax,[rbp-576]
    mov [rbp-656],rax
.xloop:
    cmp r13,r14
    jae .xdone
    ; echantillon 0
    mov rax,[rbp-640]
    shr rax,16
    mov rcx,[rbp-624]
    dec rcx
    cmp rax,rcx
    cmova rax,rcx
    mov rcx,[rbp-432]
    movzx eax,byte [rcx+rax]
    mov [rbp-496],rax
    mov rax,[rbp-592]
    add [rbp-640],rax
    cmp qword [rbp-88],1
    je .samplesdone
    mov rax,[rbp-648]
    shr rax,16
    mov rcx,[rbp-616]
    dec rcx
    cmp rax,rcx
    cmova rax,rcx
    mov rcx,[rbp-424]
    movzx eax,byte [rcx+rax]
    mov [rbp-488],rax
    mov rax,[rbp-584]
    add [rbp-648],rax
    mov rax,[rbp-656]
    shr rax,16
    mov rcx,[rbp-608]
    dec rcx
    cmp rax,rcx
    cmova rax,rcx
    mov rcx,[rbp-416]
    movzx eax,byte [rcx+rax]
    mov [rbp-480],rax
    mov rax,[rbp-576]
    add [rbp-656],rax
    cmp qword [rbp-88],4
    jne .samplesdone
    mov rax,[rbp-664]
    shr rax,16
    mov rcx,[rbp-600]
    dec rcx
    cmp rax,rcx
    cmova rax,rcx
    mov rcx,[rbp-408]
    movzx eax,byte [rcx+rax]
    mov [rbp-472],rax
    mov rax,[rbp-568]
    add [rbp-664],rax
.samplesdone:
    cmp r15,0
    je .gray
    cmp r15,1
    je .rgb
    cmp r15,4
    je .cmyk
    ; YCbCr inline, formule identique v18
    mov rcx,[rbp-488]
    sub rcx,128                    ; cb
    mov rdx,[rbp-480]
    sub rdx,128                    ; cr
    mov rax,rdx
    imul rax,91881
    sar rax,16
    add rax,[rbp-496]
    mov [rbp-504],rax              ; R
    mov rax,rcx
    imul rax,22554
    mov r8,rdx
    imul r8,46802
    add rax,r8
    sar rax,16
    mov r8,[rbp-496]
    sub r8,rax
    mov [rbp-512],r8               ; G
    mov rax,rcx
    imul rax,116130
    sar rax,16
    add rax,[rbp-496]
    mov [rbp-520],rax              ; B
    cmp r15,3
    jne .store
    ; YCCK : *K/255, division remplacee par multiplication exacte 0..255
    mov rax,[rbp-504]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-504],rax
    mov rax,[rbp-512]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-512],rax
    mov rax,[rbp-520]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-520],rax
    jmp .store
.gray:
    mov rax,[rbp-496]
    mov [rbp-504],rax
    mov [rbp-512],rax
    mov [rbp-520],rax
    jmp .store
.rgb:
    mov rax,[rbp-496]
    mov [rbp-504],rax
    mov rax,[rbp-488]
    mov [rbp-512],rax
    mov rax,[rbp-480]
    mov [rbp-520],rax
    jmp .store
.cmyk:
    mov rax,[rbp-496]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-504],rax
    mov rax,[rbp-488]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-512],rax
    mov rax,[rbp-480]
    imul rax,[rbp-472]
    mov rcx,rax
    shr rcx,8
    add rax,rcx
    add rax,128
    shr rax,8
    mov [rbp-520],rax
.store:
    mov rax,[rbp-520]
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    mov edx,eax
    mov rax,[rbp-512]
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    shl eax,8
    or edx,eax
    mov rax,[rbp-504]
    xor ecx,ecx
    cmp rax,0
    cmovl rax,rcx
    mov ecx,255
    cmp rax,255
    cmovg rax,rcx
    shl eax,16
    or edx,eax
    or edx,0xFF000000
    mov [rbx+r13*4],edx
    inc r13
    jmp .xloop
.xdone:
    inc qword [rbp-368]
    jmp .yloop
.convfail:
    pop r15
    pop r14
    pop r13
    pop rbx
    mov rax,[rbp-32]
    cmp byte [rax+INF_DETAIL],33
    je DecodeJpegNative.fail
    jmp DecodeJpegNative.fail25
.alldone:
    pop r15
    pop r14
    pop r13
    pop rbx
    mov eax,1
    jmp DecodeJpegNative.ret

; JpegYcbcrToRgb : echantillons [rbp-496..] cadre JPEG -> R/G/B [rbp-504..]
; ATTENTION offsets : v0=[rbp-496] v1=[rbp-488] v2=[rbp-480] v3=[rbp-472]
; R/G/B ecrivent [rbp-504]/[rbp-512]/[rbp-520] (hors echantillons)
JpegYcbcrToRgb:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov rax,r12
    mov rcx,[rax-488]
    sub rcx,128
    mov [rbp-8],rcx                ; cb
    mov rcx,[rax-480]
    sub rcx,128
    mov [rbp-16],rcx               ; cr
    mov rax,[rbp-16]
    imul rax,91881
    sar rax,16
    add rax,[r12-496]
    mov [r12-504],rax
    mov rax,[rbp-8]
    imul rax,22554
    mov rcx,[rbp-16]
    imul rcx,46802
    add rax,rcx
    sar rax,16
    mov rcx,[r12-496]
    sub rcx,rax
    mov [r12-512],rcx
    mov rax,[rbp-8]
    imul rax,116130
    sar rax,16
    add rax,[r12-496]
    mov [r12-520],rax
    leave
    ret

; ---------------------------------------------------------------- EXIF
; ExifFindThumb(rcx=buf, rdx=len, r8=sortie {offset dword, longueur dword})
; -> eax 1 si vignette JPEG embarquee (IFD1 tags 0201/0202) trouvee.
ExifRd16:
    movzx eax,word [rcx]
    test edx,edx
    jz .done
    xchg al,ah
.done:
    ret
ExifRd32:
    mov eax,[rcx]
    test edx,edx
    jz .done
    bswap eax
.done:
    ret

ExifFindThumb:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    cmp rdx,4
    jb .fail
    cmp word [rcx],0xD8FF
    jne .fail
    mov qword [rbp-32],2           ; pos segment
.segloop:
    mov rax,[rbp-32]
    add rax,4
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-32]
    cmp byte [rcx],0xFF
    jne .fail
    movzx eax,byte [rcx+1]
    mov [rbp-40],rax               ; marqueur
    cmp eax,0xDA
    je .fail
    cmp eax,0xD9
    je .fail
    cmp eax,0xD0
    jb .seglen
    cmp eax,0xD8
    jbe .standalone
    cmp eax,0x01
    je .standalone
.seglen:
    movzx eax,byte [rcx+2]
    shl eax,8
    movzx edx,byte [rcx+3]
    or eax,edx
    mov [rbp-48],rax               ; longueur segment
    cmp rax,2
    jb .fail
    cmp qword [rbp-40],0xE1
    jne .nextseg
    cmp rax,8
    jb .nextseg
    mov rcx,[rbp-8]
    add rcx,[rbp-32]
    cmp dword [rcx+4],0x66697845   ; "Exif"
    jne .nextseg
    cmp word [rcx+8],0
    jne .nextseg
    ; TIFF a pos+10
    mov rax,[rbp-32]
    add rax,10
    mov [rbp-56],rax               ; offset TIFF
    mov rax,[rbp-16]
    sub rax,[rbp-56]
    mov [rbp-64],rax               ; disponible depuis TIFF
    cmp rax,8
    jb .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    cmp word [rcx],0x4949          ; "II"
    je .little
    cmp word [rcx],0x4D4D          ; "MM"
    jne .fail
    mov qword [rbp-72],1
    jmp .tiffok
.little:
    mov qword [rbp-72],0
.tiffok:
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,2
    mov rdx,[rbp-72]
    call ExifRd16
    cmp eax,42
    jne .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,4
    mov rdx,[rbp-72]
    call ExifRd32
    mov [rbp-80],rax               ; offset IFD0
    ; IFD0 -> offset IFD1
    mov rax,[rbp-80]
    add rax,2
    cmp rax,[rbp-64]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-80]
    mov rdx,[rbp-72]
    call ExifRd16
    mov [rbp-88],rax               ; nombre entrees IFD0
    cmp rax,256
    ja .fail
    mov rax,[rbp-88]
    imul rax,12
    add rax,[rbp-80]
    add rax,2
    mov [rbp-96],rax               ; offset champ IFD suivant
    add rax,4
    cmp rax,[rbp-64]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-96]
    mov rdx,[rbp-72]
    call ExifRd32
    test eax,eax
    jz .fail
    mov [rbp-104],rax              ; offset IFD1
    add rax,2
    cmp rax,[rbp-64]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-104]
    mov rdx,[rbp-72]
    call ExifRd16
    mov [rbp-88],rax
    cmp rax,256
    ja .fail
    mov qword [rbp-112],0          ; jpeg offset
    mov qword [rbp-120],0          ; jpeg longueur
    mov qword [rbp-128],0          ; i
.ifd1loop:
    mov rax,[rbp-128]
    cmp rax,[rbp-88]
    jae .ifd1done
    mov rax,[rbp-104]
    add rax,2
    mov rcx,[rbp-128]
    imul rcx,12
    add rax,rcx
    mov [rbp-136],rax              ; offset entree
    add rax,12
    cmp rax,[rbp-64]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-136]
    mov rdx,[rbp-72]
    call ExifRd16
    mov [rbp-144],rax              ; tag
    cmp rax,0x0201
    je .tagval
    cmp rax,0x0202
    je .tagval
    jmp .ifd1next
.tagval:
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-136]
    add rcx,2
    mov rdx,[rbp-72]
    call ExifRd16
    mov [rbp-152],rax              ; type
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-136]
    add rcx,8
    cmp qword [rbp-152],3
    je .val16
    mov rdx,[rbp-72]
    call ExifRd32
    jmp .valdone
.val16:
    mov rdx,[rbp-72]
    call ExifRd16
.valdone:
    cmp qword [rbp-144],0x0201
    je .storeoff
    mov [rbp-120],rax
    jmp .ifd1next
.storeoff:
    mov [rbp-112],rax
.ifd1next:
    inc qword [rbp-128]
    jmp .ifd1loop
.ifd1done:
    cmp qword [rbp-112],0
    je .fail
    cmp qword [rbp-120],64
    jb .fail
    mov rax,[rbp-112]
    add rax,[rbp-120]
    cmp rax,[rbp-64]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-56]
    add rcx,[rbp-112]
    cmp word [rcx],0xD8FF
    jne .fail
    mov rax,[rbp-56]
    add rax,[rbp-112]
    mov rcx,[rbp-24]
    mov [rcx],eax
    mov rax,[rbp-120]
    mov [rcx+4],eax
    mov eax,1
    leave
    ret
.nextseg:
    mov rax,[rbp-48]
    add rax,2
    add [rbp-32],rax
    jmp .segloop
.standalone:
    add qword [rbp-32],2
    jmp .segloop
.fail:
    xor eax,eax
    leave
    ret
