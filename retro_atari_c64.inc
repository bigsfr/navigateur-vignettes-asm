; ============================================================================
; retro_atari_c64.inc - decodeurs retro Atari ST / C64 / FLI-FLC /
; MacPaint / GEM IMG, 100% assembleur maison, Haswell x86-64, aucune
; librairie de decodage, aucun appel Windows : fonctions pures
; memoire -> BGRA pleine resolution, meme ABI que formats1.inc
; (rcx=buf, rdx=len, r8d=thumbSize ignore, r9=info ; retour 1 ok,
; 0 echec, 2 outCap insuffisant (srcW/H poses), 3 workCap insuffisant
; (workNeeded pose), 4 sans decodeur / signature ou extension non
; reconnue). Inclure APRES decoders.inc (INF_*, BudgetInit/
; BudgetCharge). Ne depend d'aucun autre .inc. Registres preserves :
; rbx, rbp, rdi, rsi, r12-r15. Bornes strictes : toute lecture est
; bornee par len (<= 2 Gio-1), dimensions <= 64 Mpx, donnees tronquees
; = echec (jamais d'image partielle rendue comme ok), reliquat apres
; l'image ignore. Budget dur : BudgetCharge(4096 + len/8 + pixels/8)
; une fois les dimensions connues ; depassement = retour 0 detail 33.
; Alpha toujours 255. INF_SCALE=1, INF_OUTW/H = INF_SRCW/H.
;
; Detail (info+64) = 74 | contexte<<8. Octet bas remplace par 16
; (outCap), 17 (workCap), 33 (budget) en conservant le contexte.
; Contextes : 0 inconnu (retour 4), 1 PI1, 2 PI2, 3 PI3, 4 PC1,
; 5 PC2, 6 PC3, 7 NEOchrome, 8 Spectrum SPC, 9 Spectrum SPS,
; 10 Spectrum SPU, 11 Koala KOA/KLA, 12 Doodle DD/DDL,
; 13 Art Studio AAS (hi-res), 14 Advanced Art Studio (multicolore,
; .ocp ou .aas de 10018 o), 15 FLI, 16 FLC, 17 MacPaint nu,
; 18 MacPaint enveloppe (MacBinary 128 o ou prefixe 512 o),
; 19 GEM IMG 1..8 plans, 20 GEM IMG 16/24 plans packes.
; INF_FMT : 'A' Atari DEGAS/NEO, 'S' Spectrum, 'C' C64, 'F' FLI/FLC,
; 'M' MacPaint, 'G' GEM IMG.
;
; ENTREES (toutes meme ABI, sauf mention) :
;   DecodeRetroAtariC64Native : dispatch par contenu/taille (voir
;     ci-dessous). Les formats sans signature (DEGAS brut, C64,
;     MacPaint nu) n'y sont reconnus que sur taille/charge exactes
;     ou validation complete du flux ; en cas d'ambiguite reelle
;     (SPC contre SPS, AAS hi-res contre multicolore, Doodle contre
;     Art Studio a taille egale) l'extension tranche, d'ou :
;   DecodeRetroExtNative(rcx,rdx,r8d,r9, ext) : 5e argument Win64
;     sur la pile (a l'entree [rsp+40], apres l'adresse de retour et
;     les 32 o d'ombre ; [rbp+48] apres push rbp), pointeur vers
;     l'extension ASCII terminee par NUL, point initial optionnel,
;     casse ignoree : pi1 pi2 pi3 pc1 pc2 pc3 neo spc sps spu koa
;     kla dd ddl aas art ocp fli flc macp mpnt mac pntg img ximg.
;     Extension inconnue ou NULL = retour 4 contexte 0.
;   Entrees par format (signature/taille verifiees, retour 0 si le
;     fichier n'est pas de ce format, jamais 4) :
;     DecodeRetroPi1Native/Pi2/Pi3/Pc1/Pc2/Pc3, DecodeRetroDegasNative
;     (PI/PC selon bit 15), DecodeRetroNeoNative,
;     DecodeRetroSpcNative/SpsNative/SpuNative,
;     DecodeRetroKoalaNative, DecodeRetroDoodleNative,
;     DecodeRetroArtStudioNative (AAS hi-res ou multicolore selon
;     taille), DecodeRetroFliNative (FLI ou FLC selon magie),
;     DecodeRetroMacPaintNative, DecodeRetroGemImgNative.
;   Integration conseillee (main.asm non modifie ici) : router par
;   extension via DecodeRetroExtNative quand l'extension est dans la
;   table ci-dessus, sinon DecodeRetroAtariC64Native en repli avant
;   le placeholder (apres les formats a signature forte PNG/JPEG/...).
;
; Work (INF_WORKNEED) : 0 sauf PC1/2/3 (32000, ecran deplie),
; SPC/SPS (50944 = 31840 pixels + 597*16*2 palettes), FLI/FLC
; (W*H, canevas d'indices), GEM IMG (2*plans*ceil(W/8), ligne
; courante + precedente pour replication verticale/copie dessus).
;
; FORMATS ET CHOIX DOCUMENTES :
; Atari ST (DEGAS PI1/2/3, PC1/2/3, NEOchrome) : mot BE resolution
; 0=320x200 4 plans, 1=640x200 2 plans, 2=640x400 1 plan ; palette
; 16 mots BE 0RGB (3 bits/canal, echelle arrondie v*255/7). Palette
; STe detectee si un mot utilise un bit bas STe (bits 11/7/3) et
; aucun mot n'a de quartet haut : 4 bits/canal, echelle v*17.
; Sinon les bits inutilises sont masques (Art Studio ST y stocke
; des donnees). Brut : 32000 o d'ecran, plans entrelaces par mot de
; 16 pixels, MSB a gauche, plan 0 = bit bas de l'indice ; trailer
; couleur-cyclante Elite de 32 o tolere/ignore. PC : bit 15 du mot
; de resolution, PackBits (0..127 litteral n+1, 128 nop, 129..255
; repete 257-n) depliant 32000 o ligne par ligne, plan par plan
; dans la ligne ; un paquet ne doit pas franchir une frontiere de
; 40 o (contrainte du chargeur Elite). Haute resolution : palette
; ignoree sauf bit 0 du mot 0 : 1 = noir sur blanc (indice 0 blanc,
; 1 noir), 0 = blanc sur noir. NEO : en-tete 128 o (mot 0 = 0,
; resolution, palette a +4), ecran a +128, 32128 o minimum.
; Spectrum 512 (SPC/SPS/SPU) : 320x199 (199 lignes stockees, la
; 200e n'existe pas dans le format), 3 banques de 16 couleurs par
; ligne, banque choisie par x et l'indice c (t=10c+1 si c pair,
; 10c-5 si impair ; c, c+16 ou c+32 selon x<t, x<t+160, sinon).
; SPU : 51104 o, en-tete 160 o ignore (5BIT = palette Enhanced
; 5 bits/canal, echelle v*255/31), pixels entrelaces a +160,
; palettes 199*48 mots a +32000. SPC/SPS : "SP\0\0", longueurs BE32
; des flux pixels/palettes. SPC : RLE 0..127 litteral n+1,
; 128..255 repete 258-n ; pixels plan par plan (199 lignes de
; 40 o par plan) ; palette par groupe de 16 : masque BE16 puis un
; mot BE par bit pose, bit 0 d'abord. SPS : RLE inverse (0..127
; repete n+3, 128..255 litteral n-127) ; ordre des pixels selon le
; bit bas du dernier octet du flux palette (1 = plan par plan comme
; SPC, 0 = bandes verticales : par plan, par colonne de 16 pixels,
; les 199 octets hauts des mots puis les 199 octets bas) ; palette
; en flux de bits MSB d'abord, par groupe : masque 14 bits pour les
; couleurs 1..14 dans l'ordre, puis 9 bits RGB (3+3+3) par bit
; pose, couleurs 0 et 15 noires. SPC et SPS ont le meme en-tete :
; le dispatch contenu valide les deux interpretations (expansion
; exacte + consommation exacte des palettes) et choisit SPC si elle
; valide, sinon SPS ; l'extension leve l'ambiguite residuelle.
; C64 (320x200, cellules 8x8, palette VIC-II Pepto figee ci-dessous) :
; Koala 10003 o (charge $6000, bitmap 8000, ecran 1000, couleur
; 1000, fond 1 ; variantes 10001 sans charge et 10004 tolerees en
; entree par format/extension), multicolore : paires de bits
; 00=fond, 01=quartet haut ecran, 10=quartet bas ecran,
; 11=couleur RAM, pixel double en largeur. Doodle 9218 o (charge
; $5C00, ecran 1024 puis bitmap 8192 dont 8000 utiles ; 9026 et
; 9002 sans bourrage acceptes), hi-res : bit 1 = quartet haut,
; 0 = quartet bas. Art Studio AAS 9009 o (charge $2000, bitmap
; 8000, ecran 1000, bordure ignoree) hi-res ; Advanced 10018 o
; (bitmap, ecran, fond a +9003, couleur a +9018) multicolore.
; FLI/FLC : premiere frame seulement, profondeur 8 indexee (16/24
; refuses), en-tete 128 o, magie AF11/AF12, chunks PREFIX/inconnus
; sautes, sous-chunks COLOR64 (11, canaux 6 bits echelle
; (v<<2)|(v>>4)), COLOR256 (4, 8 bits), BLACK (13), BRUN (15,
; compte de paquets par ligne consomme et ignore, signe positif =
; repete, negatif = litteral), COPY (16), LC (12, delta octet,
; positif = litteral, negatif = repete, 0 = saut seul), SS2 (7,
; delta mot : opcodes 11xxxxxx saut de lignes en valeur absolue du
; mot signe, 10xxxxxx dernier pixel de ligne, sinon nombre de
; paquets ; paquets en mots, positif = copie, negatif = repete).
; Canevas initial indice 0, palette initiale noire.
; MacPaint (576x720, 1 bit, 1 = noir) : en-tete 512 o (version +
; motifs, ignores), 720 lignes PackBits de 72 o chacune, paquet ne
; franchissant pas la ligne. Enveloppes tolerees : MacBinary
; 128 o (octet 0 = 0, longueur de nom 1..63, type PNTG a +65,
; longueur du data fork BE32 a +83 respectee si plausible) et
; prefixe de 512 o avant le data fork ; le candidat retenu est le
; premier dont les 720 lignes se deplient exactement.
; GEM IMG : en-tete BE de mots (version 1..3, longueur d'en-tete
; en mots >= 8, plans, longueur de motif 0..8, taille pixel
; ignoree, largeur, hauteur), donnees par ligne puis par plan,
; ceil(W/8) o par plan, MSB a gauche. Enregistrements : 00 00 FF n
; replication verticale (n lignes au total, en debut de ligne),
; 00 n motif (motif de longueur d'en-tete repete n fois),
; 80 n litteral (n=0 vaut 256, extension captures XIMG),
; 00 00 nn copie de la ligne du dessus (nn+1 o, extension XIMG),
; 01..7F course de 00, 81..FF course de FF (compte en octets).
; Plans 1 : 1 = noir, 0 = blanc. Plans 2..8 : indice plan 0 = bit
; bas ; palette XIMG si signature a l'offset 16 et format couleur
; 0 (triplets BE 0..1000, echelle arrondie v*255/1000, indice =
; numero de pen direct) ; sans XIMG utilisable, palette par defaut
; documentee : 3/4 plans = bits R,G,B[,intensite] (canal =
; bit ? (intensite?255:170) : (intensite?85:0)), autres profondeurs
; rampe de gris reguliere. Plans 16/24 : pixels packes RGB565 BE /
; RGB, ligne de plans*ceil(W/8) o (bourrage inclus).
; ============================================================================

%define RL_BUF    -8
%define RL_LEN    -16
%define RL_INFO   -24
%define RL_CTX    -32
%define RL_W      -40
%define RL_H      -48
%define RL_POS    -56
%define RL_AUX1   -64
%define RL_AUX2   -72
%define RL_AUX3   -80
%define RL_AUX4   -88
%define RL_X      -96
%define RL_Y      -104
%define RL_I      -112
%define RL_J      -120
%define RL_TMP    -128
%define RL_TMP2   -136
%define RL_ROWBYTES -144
%define RL_PLANES -152
%define RL_WORKNEED -160
%define RL_END    -168
%define RL_REPEAT -176
%define RL_RES    -184
%define RL_OFF2   -192
%define RL_BG     -200
%define RL_BITPOS -208
%define RL_PALMODE -216
%define RL_LAYOUT -224
%define RL_BOUND  -232
%define RL_OUTCUR -240
%define RL_SRCPTR -248
%define RL_DSTPTR -256
%define RL_DSTREM -264
%define RL_MODE   -272
%define RL_EXT    -280
%define RL_FRAMEEND -288
%define RL_CUROFF -296
%define RL_SAVECTX -304
; palette BGRA 256 entrees : [rbp-1536 .. rbp-513]
; tampon ligne 512 o     : [rbp-2048 .. rbp-1537]

; ---------------------------------------------------------------- entrees
DecodeRetroPi1Native:
    mov eax,1
    jmp RetroCore
DecodeRetroPi2Native:
    mov eax,2
    jmp RetroCore
DecodeRetroPi3Native:
    mov eax,3
    jmp RetroCore
DecodeRetroPc1Native:
    mov eax,4
    jmp RetroCore
DecodeRetroPc2Native:
    mov eax,5
    jmp RetroCore
DecodeRetroPc3Native:
    mov eax,6
    jmp RetroCore
DecodeRetroNeoNative:
    mov eax,7
    jmp RetroCore
DecodeRetroSpcNative:
    mov eax,8
    jmp RetroCore
DecodeRetroSpsNative:
    mov eax,9
    jmp RetroCore
DecodeRetroSpuNative:
    mov eax,10
    jmp RetroCore
DecodeRetroKoalaNative:
    mov eax,11
    jmp RetroCore
DecodeRetroDoodleNative:
    mov eax,12
    jmp RetroCore
DecodeRetroArtStudioNative:
    mov eax,40                  ; AAS hi-res ou Advanced selon taille
    jmp RetroCore
DecodeRetroFliNative:
    mov eax,41                  ; FLI ou FLC selon magie
    jmp RetroCore
DecodeRetroMacPaintNative:
    mov eax,35
    jmp RetroCore
DecodeRetroGemImgNative:
    mov eax,36
    jmp RetroCore
DecodeRetroDegasNative:
    mov eax,30
    jmp RetroCore
DecodeRetroExtNative:
    mov r10,[rsp+40]            ; 5e arg Win64 (retour + ombre 32 o)
    mov eax,200
    jmp RetroCore
DecodeRetroAtariC64Native:
    mov eax,201
    jmp RetroCore

; ---------------------------------------------------------------- coeur
; RetroCore(eax=ctx/famille, rcx=buf, rdx=len, r8d=thumb, r9=info,
;           r10=ext si eax=200)
RetroCore:
    push rbp
    mov rbp,rsp
    sub rsp,2048
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov [rbp+RL_BUF],rcx
    mov [rbp+RL_LEN],rdx
    mov [rbp+RL_INFO],r9
    mov [rbp+RL_CTX],rax
    mov [rbp+RL_EXT],r10
    mov rbx,rcx                 ; buf
    mov r14,rdx                 ; len
    mov r15,r9                  ; info
    test r9,r9
    jz .fail0
    mov rcx,r9
    call BudgetInit
    mov dword [r15+INF_SRCW],0
    mov dword [r15+INF_SRCH],0
    mov dword [r15+INF_OUTW],0
    mov dword [r15+INF_OUTH],0
    mov dword [r15+INF_SCALE],1
    mov dword [r15+INF_FMT],0
    mov qword [r15+INF_WORKNEED],0
    mov dword [r15+INF_DETAIL],74
    mov qword [rbp+RL_WORKNEED],0
    mov qword [rbp+RL_PALMODE],0
    mov qword [rbp+RL_LAYOUT],0
    mov qword [rbp+RL_BOUND],0
    mov qword [rbp+RL_SAVECTX],0
    cmp qword [rbp+RL_BUF],0
    je .fail
    cmp qword [rbp+RL_LEN],2
    jb .short
    cmp qword [rbp+RL_LEN],2147483647
    ja .fail
    mov rax,[rbp+RL_CTX]
    cmp rax,200
    je .byext
    cmp rax,201
    je .sniff
    jmp .dispatch
.short:
    cmp qword [rbp+RL_CTX],200
    jae .unknown
    jmp .fail
.byext:
    call RParseExt              ; -> rax ctx ou 0
    test rax,rax
    jz .unknown
    mov [rbp+RL_CTX],rax
    jmp .dispatch
.sniff:
    call RSniff                 ; -> rax ctx/famille ou 0
    test rax,rax
    jz .unknown
    mov [rbp+RL_CTX],rax
.dispatch:
    call RSetDetail
    cmp qword [rbp+RL_CTX],73
    jb .beforeimagic
    cmp qword [rbp+RL_CTX],75
    jbe At82Imagic
.beforeimagic:
    cmp qword [rbp+RL_CTX],70
    jb .oldextra
    cmp qword [rbp+RL_CTX],72
    jbe At77Extra
.oldextra:
    cmp qword [rbp+RL_CTX],42
    jb .legacy
    cmp qword [rbp+RL_CTX],48
    jbe At73Raw
    cmp qword [rbp+RL_CTX],52
    jbe At76Tiny
    cmp qword [rbp+RL_CTX],53
    je At76Stad
    cmp qword [rbp+RL_CTX],56
    jbe At76Dali
    cmp qword [rbp+RL_CTX],59
    jbe At76Tiny
.legacy:
    mov rax,[rbp+RL_CTX]
    cmp rax,7
    je .h_neo
    cmp rax,6
    jbe .h_degas               ; 1..6
    cmp rax,30
    je .h_degas
    cmp rax,10
    jbe .h_spectrum            ; 8,9,10
    cmp rax,11
    je .h_koala
    cmp rax,12
    je .h_doodle
    cmp rax,13
    je .h_art
    cmp rax,14
    je .h_advart
    cmp rax,40
    je .h_artauto
    cmp rax,15
    je .h_fli
    cmp rax,16
    je .h_fli
    cmp rax,41
    je .h_fli
    cmp rax,35
    je .h_mac
    cmp rax,17
    je .h_mac
    cmp rax,18
    je .h_mac
    cmp rax,36
    je .h_gem
    cmp rax,19
    je .h_gem
    cmp rax,20
    je .h_gem
    cmp rax,33
    je .h_c64auto
    jmp .unknown
.h_neo:
    jmp RDoNeo
.h_degas:
    jmp RDoDegas
.h_spectrum:
    jmp RDoSpectrum
.h_koala:
    jmp RDoKoala
.h_doodle:
    jmp RDoDoodle
.h_art:
    jmp RDoArt
.h_advart:
    jmp RDoAdvArt
.h_artauto:
    jmp RDoArtAuto
.h_fli:
    jmp RDoFli
.h_mac:
    jmp RDoMac
.h_gem:
    jmp RDoGem
.h_c64auto:
    jmp RDoC64Auto
.unknown:
    mov qword [rbp+RL_CTX],0
    call RSetDetail
    mov eax,4
    jmp .ret
.fail:
    call RSetDetail
    xor eax,eax
    jmp .ret
.fail0:
    xor eax,eax
.ret:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    add rsp,2048
    pop rbp
    ret

; RSetDetail : detail=74|ctx<<8 (ctx>=100 -> 74), INF_FMT selon ctx.
; Preserve tout sauf rax,rdx.
RSetDetail:
    mov rax,[rbp+RL_CTX]
    cmp rax,100
    jae .plain
    shl rax,8
    or rax,74
    mov [r15+INF_DETAIL],eax
    mov rax,[rbp+RL_CTX]
    test rax,rax
    jz .nofmt
    cmp rax,42
    jae .fmtA
    cmp rax,7
    jbe .fmtA
    cmp rax,10
    jbe .fmtS
    cmp rax,14
    jbe .fmtC
    cmp rax,16
    jbe .fmtF
    cmp rax,18
    jbe .fmtM
    cmp rax,20
    jbe .fmtG
    cmp rax,30
    je .fmtA
    cmp rax,33
    je .fmtC
    cmp rax,35
    je .fmtM
    cmp rax,36
    je .fmtG
    cmp rax,40
    je .fmtC
    cmp rax,41
    je .fmtF
.nofmt:
    ret
.plain:
    mov dword [r15+INF_DETAIL],74
    ret
.fmtA:
    mov dword [r15+INF_FMT],'A'
    ret
.fmtS:
    mov dword [r15+INF_FMT],'S'
    ret
.fmtC:
    mov dword [r15+INF_FMT],'C'
    ret
.fmtF:
    mov dword [r15+INF_FMT],'F'
    ret
.fmtM:
    mov dword [r15+INF_FMT],'M'
    ret
.fmtG:
    mov dword [r15+INF_FMT],'G'
    ret

; RInitDims : [RL_W],[RL_H],[RL_WORKNEED] poses par l'appelant.
; Pose src/out, verifie 64 Mpx, outCap (retour 2, detail bas 16),
; workCap (retour 3, detail bas 17, workNeeded pose), budget
; (retour 0, detail bas 33 pose par BudgetCharge). Retour 1 si ok.
; Ecrase rax,rcx,rdx,r8,r9,r10,r11 ; preserve rbx,r12-r15.
RInitDims:
    mov rax,[rbp+RL_W]
    test rax,rax
    jz .bad
    cmp rax,65535
    ja .bad
    mov rdx,[rbp+RL_H]
    test rdx,rdx
    jz .bad
    cmp rdx,65535
    ja .bad
    mov [r15+INF_SRCW],eax
    mov [r15+INF_OUTW],eax
    mov eax,edx
    mov [r15+INF_SRCH],eax
    mov [r15+INF_OUTH],eax
    mov rax,[rbp+RL_W]
    imul rax,[rbp+RL_H]         ; pixels
    cmp rax,67108864
    ja .bad
    mov [rbp+RL_TMP],rax
    lea rdx,[rax*4]
    cmp rdx,[r15+INF_OUTCAP]
    ja .outcap
    cmp qword [r15+INF_OUTPTR],0
    je .outcap
    mov rax,[rbp+RL_WORKNEED]
    mov [r15+INF_WORKNEED],rax
    test rax,rax
    jz .budget
    cmp rax,[r15+INF_WORKSIZE]
    ja .workcap
    cmp qword [r15+INF_WORKPTR],0
    je .workcap
.budget:
    mov rdx,[rbp+RL_LEN]
    shr rdx,3
    mov rax,[rbp+RL_TMP]
    shr rax,3
    add rdx,rax
    add rdx,4096
    mov rcx,r15
    call BudgetCharge
    test eax,eax
    jz .bad0                    ; detail 33 deja pose
    mov rax,[r15+INF_OUTPTR]
    mov [rbp+RL_OUTCUR],rax
    mov eax,1
    ret
.outcap:
    mov byte [r15+INF_DETAIL],16
    mov eax,2
    ret
.workcap:
    mov byte [r15+INF_DETAIL],17
    mov eax,3
    ret
.bad:
    xor eax,eax
    ret
.bad0:
    xor eax,eax
    ret

; Lectures bornees par l'appelant (offset dans rax -> eax).
; Ecrase rax,rdx.
RBE16:
    movzx eax,word [rbx+rax]
    xchg al,ah
    ret
RBE32:
    mov eax,[rbx+rax]
    bswap eax
    ret
RLE16:
    movzx eax,word [rbx+rax]
    ret
RLE32:
    mov eax,[rbx+rax]
    ret

; ---------------------------------------------------------------- extension
; RParseExt : [RL_EXT] -> rax ctx/famille ou 0. Table RetroExtTab :
; chaines NUL terminees, octet ctx, 0 final.
RParseExt:
    mov rsi,[rbp+RL_EXT]
    test rsi,rsi
    jz .no
    cmp byte [rsi],'.'
    jne .start
    inc rsi
.start:
    lea rdi,[RetroExtTab]
.entry:
    cmp byte [rdi],0
    je .no
    mov rcx,rsi
    mov rdx,rdi
.cmp:
    movzx eax,byte [rdx]
    test eax,eax
    jz .endstr
    movzx r8d,byte [rcx]
    cmp r8d,'A'
    jb .norm
    cmp r8d,'Z'
    ja .norm
    add r8d,32
.norm:
    cmp eax,r8d
    jne .next
    inc rcx
    inc rdx
    jmp .cmp
.endstr:
    cmp byte [rcx],0
    jne .next
    movzx eax,byte [rdx+1]
    ret
.next:
    cmp byte [rdi],0
    je .adv
    inc rdi
    jmp .next
.adv:
    add rdi,2
    jmp .entry
.no:
    xor eax,eax
    ret

; ---------------------------------------------------------------- sniff
; RSniff -> rax ctx/famille ou 0 (inconnu). Ordre : signatures fortes,
; tailles exactes sans signature, DEGAS compresse, GEM plausible,
; MacPaint valide par depliage complet des 720 lignes.
RSniff:
    ; FLI/FLC : magie LE a +4
    cmp r14,128
    jb .notfli
    mov eax,4
    call RLE16
    cmp eax,0xAF11
    je .fli
    cmp eax,0xAF12
    je .flc
.notfli:
    ; Spectrum SPC/SPS : "SP\0\0" + longueurs plausibles
    cmp r14,12
    jb .notsp
    cmp dword [rbx],0x00005053  ; 'S','P',0,0 en LE
    jne .notsp
    mov eax,4
    call RBE32
    mov [rbp+RL_AUX1],rax
    mov eax,8
    call RBE32
    add rax,[rbp+RL_AUX1]
    add rax,12
    cmp rax,r14
    ja .notsp
    cmp qword [rbp+RL_AUX1],0
    je .notsp
    test eax,eax
    jz .notsp
    ; valide SPC puis SPS (expansion + palettes exactes)
    mov qword [rbp+RL_MODE],1
    call RValidateSpectrum
    test eax,eax
    jnz .spc
    mov qword [rbp+RL_MODE],2
    call RValidateSpectrum
    test eax,eax
    jnz .sps
    xor eax,eax
    ret
.spc:
    mov eax,8
    ret
.sps:
    mov eax,9
    ret
.fli:
    mov eax,15
    ret
.flc:
    mov eax,16
    ret
.notsp:
    ; SPU taille exacte
    cmp r14,51104
    je .spu
    ; NEO taille exacte, mot 0 nul, resolution <= 2
    cmp r14,32128
    jne .notneo
    xor eax,eax
    call RBE16
    test eax,eax
    jnz .notneo
    mov eax,2
    call RBE16
    cmp eax,2
    ja .notneo
    mov eax,7
    ret
.notneo:
    ; DEGAS brut taille exacte (trailer Elite tolere)
    cmp r14,32034
    je .degaschk
    cmp r14,32066
    je .degaschk
    jmp .notdegas
.degaschk:
    xor eax,eax
    call RBE16
    mov edx,eax
    and edx,0x7FFC
    jnz .notdegas
    and eax,3
    cmp eax,2
    ja .notdegas
    mov eax,30
    ret
.notdegas:
    ; C64 tailles exactes + adresse de charge
    call RSniffC64
    test eax,eax
    jnz .ret
    ; MacBinary PNTG
    cmp r14,640
    jb .notmacbin
    cmp byte [rbx],0
    jne .notmacbin
    movzx eax,byte [rbx+1]
    cmp eax,1
    jb .notmacbin
    cmp eax,63
    ja .notmacbin
    cmp dword [rbx+65],0x47544E50 ; 'PNTG' en LE
    jne .notmacbin
    mov eax,35
    ret
.notmacbin:
    ; DEGAS compresse : bit 15, resolution <= 2, taille < brut
    cmp r14,34
    jbe .notpc
    xor eax,eax
    call RBE16
    test eax,0x8000
    jz .notpc
    mov edx,eax
    and edx,0x7FFC
    jnz .notpc
    and eax,3
    cmp eax,2
    ja .notpc
    mov eax,30
    ret
.notpc:
    ; GEM IMG plausible
    call RGemPlausible
    test eax,eax
    jnz .gem
    ; MacPaint nu / prefixe 512 : validation complete
    cmp r14,1952
    jb .no
    cmp r14,54000
    ja .no
    xor eax,eax
    call RMacValidate           ; offset 0
    test eax,eax
    jnz .mac
    mov eax,512
    call RMacValidate
    test eax,eax
    jnz .mac
.no:
    xor eax,eax
    ret
.spu:
    mov eax,10
    ret
.gem:
    mov eax,36
    ret
.mac:
    mov eax,35
.ret:
    ret

; RSniffC64 -> rax ctx ou 0 (taille exacte + charge connue)
RSniffC64:
    cmp r14,2
    jb .no
    movzx eax,word [rbx]        ; charge LE
    cmp r14,10003
    je .koala
    cmp r14,9218
    je .doodle
    cmp r14,9026
    je .doodle
    cmp r14,9009
    je .art
    cmp r14,10018
    je .adv
.no:
    xor eax,eax
    ret
.koala:
    cmp eax,0x6000
    je .k
    cmp eax,0x2000
    je .k
    cmp eax,0x4000
    je .k
    cmp eax,0xA000
    je .k
    jmp .no
.k:
    mov eax,11
    ret
.doodle:
    cmp eax,0x5C00
    jne .no
    mov eax,12
    ret
.art:
    cmp eax,0x2000
    jne .no
    mov eax,13
    ret
.adv:
    cmp eax,0x2000
    jne .no
    mov eax,14
    ret

; RGemPlausible -> eax 1/0 : en-tete BE coherent.
RGemPlausible:
    cmp r14,16
    jb .no
    xor eax,eax
    call RBE16                  ; version
    cmp eax,1
    jb .no
    cmp eax,3
    ja .no
    mov eax,2
    call RBE16                  ; longueur en-tete (mots)
    cmp eax,8
    jb .no
    lea rax,[rax*2]
    cmp rax,r14
    ja .no
    mov eax,4
    call RBE16                  ; plans
    cmp eax,1
    jb .no
    cmp eax,8
    jbe .planesok
    cmp eax,16
    je .planesok
    cmp eax,24
    jne .no
.planesok:
    mov eax,6
    call RBE16                  ; longueur motif
    cmp eax,8
    ja .no
    mov eax,12
    call RBE16                  ; largeur
    test eax,eax
    jz .no
    mov eax,14
    call RBE16                  ; hauteur
    test eax,eax
    jz .no
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; ---------------------------------------------------------------- palettes
; RAtariPalMode : scanne 16 mots BE a l'offset [RL_AUX1] ; pose
; [RL_PALMODE] 1 (STe) si un bit bas STe est utilise et aucun
; quartet haut, sinon 0 (ST). Preserve rbx,r12-r15.
RAtariPalMode:
    mov qword [rbp+RL_PALMODE],0
    xor ecx,ecx                 ; i
    xor edx,edx                 ; vu bit STe
.scan:
    cmp ecx,16
    jae .done
    mov rax,[rbp+RL_AUX1]
    lea rax,[rax+rcx*2]
    push rcx
    push rdx
    call RBE16
    pop rdx
    pop rcx
    test eax,0xF000
    jnz .st                     ; donnees dans le haut : lecture ST
    test eax,0x0888
    jz .next
    mov edx,1
.next:
    inc ecx
    jmp .scan
.done:
    mov [rbp+RL_PALMODE],rdx
.st:
    ret

; RAtariWord : eax mot palette -> eax BGRA selon [RL_PALMODE]
; (0 ST 3 bits, 1 STe 4 bits, 2 Enhanced 5 bits). Ecrase rcx,rdx,r8,r9.
RAtariWord:
    cmp qword [rbp+RL_PALMODE],2
    je .enh
    cmp qword [rbp+RL_PALMODE],1
    je .ste
    ; ST : R bits 10-8, G 6-4, B 2-0, echelle arrondie /7
    mov ecx,eax
    shr ecx,8
    and ecx,7
    imul ecx,255
    add ecx,3
    mov r8d,ecx                 ; R*255+3 (division ci-dessous)
    mov ecx,eax
    shr ecx,4
    and ecx,7
    imul ecx,255
    add ecx,3
    mov r9d,ecx
    and eax,7
    imul eax,255
    add eax,3
    ; diviser eax(B), r9d(G), r8d(R) par 7
    xor edx,edx
    mov ecx,7
    div ecx
    mov edx,eax                 ; B
    mov eax,r9d
    push rdx
    xor edx,edx
    div ecx
    mov r9d,eax                 ; G
    mov eax,r8d
    xor edx,edx
    div ecx                     ; R dans eax
    pop rdx
    jmp .pack
.ste:
    ; 4 bits : haut = bits ST, bas = bit 11/7/3 ; echelle *17
    mov ecx,eax
    shr ecx,7                   ; R haut bits 10-8 -> 3-1
    and ecx,0xE
    mov edx,eax
    shr edx,11
    and edx,1
    or ecx,edx
    imul ecx,17
    mov r8d,ecx                 ; R
    mov ecx,eax
    shr ecx,3                   ; G haut bits 6-4 -> 3-1
    and ecx,0xE
    mov edx,eax
    shr edx,7
    and edx,1
    or ecx,edx
    imul ecx,17
    mov r9d,ecx                 ; G
    mov ecx,eax
    shl ecx,1                   ; B haut bits 2-0 -> 3-1
    and ecx,0xE
    mov edx,eax
    shr edx,3
    and edx,1
    or ecx,edx
    imul ecx,17
    mov edx,ecx                 ; B
    mov eax,r8d
    jmp .pack
.enh:
    ; 5 bits : R = bits10-8<<2 | bit11<<1 | bit15, etc. /31 arrondi
    mov ecx,eax
    shr ecx,6                   ; bits10-8 -> 4-2
    and ecx,0x1C
    mov edx,eax
    shr edx,10                  ; bit11 -> 1
    and edx,2
    or ecx,edx
    mov edx,eax
    shr edx,15
    and edx,1
    or ecx,edx
    imul ecx,255
    add ecx,15
    mov r8d,ecx
    mov ecx,eax
    shr ecx,2                   ; G bits6-4 -> 4-2
    and ecx,0x1C
    mov edx,eax
    shr edx,6                   ; bit7 -> 1
    and edx,2
    or ecx,edx
    mov edx,eax
    shr edx,14
    and edx,1
    or ecx,edx
    imul ecx,255
    add ecx,15
    mov r9d,ecx
    mov ecx,eax
    shl ecx,2                   ; B bits2-0 -> 4-2
    and ecx,0x1C
    mov edx,eax
    shr edx,2                   ; bit3 -> 1
    and edx,2
    or ecx,edx
    mov edx,eax
    shr edx,13
    and edx,1
    or ecx,edx
    imul ecx,255
    add ecx,15
    xor edx,edx
    mov eax,ecx
    mov ecx,31
    div ecx
    mov edx,eax                 ; B
    mov eax,r9d
    push rdx
    xor edx,edx
    div ecx
    mov r9d,eax                 ; G
    mov eax,r8d
    xor edx,edx
    div ecx                     ; R
    pop rdx
.pack:
    ; eax=R, r9d=G, edx=B
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,edx
    or eax,0xFF000000
    ret

; RAtariPalette : 16 mots BE a l'offset [RL_AUX1] -> palette BGRA
; locale. Pose le mode ST/STe (sauf Enhanced deja pose par SPU).
RAtariPalette:
    cmp qword [rbp+RL_PALMODE],2
    je .conv
    call RAtariPalMode
.conv:
    mov qword [rbp+RL_I],0
.loop:
    cmp qword [rbp+RL_I],16
    jae .done
    mov rax,[rbp+RL_AUX1]
    mov rcx,[rbp+RL_I]
    lea rax,[rax+rcx*2]
    call RBE16
    call RAtariWord
    lea rdx,[rbp-1536]
    mov rcx,[rbp+RL_I]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RL_I]
    jmp .loop
.done:
    ret

; RSetPal : eax indice, edx BGRA -> palette locale
RSetPal:
    lea rcx,[rbp-1536]
    mov [rcx+rax*4],edx
    ret

; ---------------------------------------------------------------- RLE
; RExpand : deplie [RL_MODE] (0 PackBits, 1 SPC, 2 SPS) depuis
; [RL_POS] borne par [RL_END], vers [RL_DSTPTR] (0 = validation
; seule, rien n'est ecrit), exactement [RL_DSTREM] octets.
; [RL_BOUND] != 0 : aucun paquet ne franchit un multiple de BOUND
; octets de sortie. Met [RL_POS] a jour. Retour eax 1/0.
; Ecrase rax,rcx,rdx,r8,r9,r10,r11 ; preserve rbx,r12-r15.
RExpand:
    mov qword [rbp+RL_TMP],0    ; produits
.loop:
    cmp qword [rbp+RL_DSTREM],0
    je .ok
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae .bad
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    ; decoder controle -> r8d compte, r9d 1=litteral 0=repete
    cmp qword [rbp+RL_MODE],1
    je .spc
    cmp qword [rbp+RL_MODE],2
    je .sps
    ; PackBits
    cmp eax,128
    je .loop                    ; nop
    jb .lit1
    mov r8d,257
    sub r8d,eax
    xor r9d,r9d
    jmp .have
.lit1:
    lea r8d,[rax+1]
    mov r9d,1
    jmp .have
.spc:
    cmp eax,128
    jb .lit1
    mov r8d,258
    sub r8d,eax
    xor r9d,r9d
    jmp .have
.sps:
    cmp eax,128
    jb .spsrep
    lea r8d,[rax-127]
    mov r9d,1
    jmp .have
.spsrep:
    lea r8d,[rax+3]
    xor r9d,r9d
.have:
    mov rax,r8
    cmp rax,[rbp+RL_DSTREM]
    ja .bad
    cmp qword [rbp+RL_BOUND],0
    je .boundok
    mov rax,[rbp+RL_TMP]
    xor edx,edx
    div qword [rbp+RL_BOUND]    ; rdx = position dans le bloc
    add rdx,r8
    cmp rdx,[rbp+RL_BOUND]
    ja .bad
.boundok:
    test r9d,r9d
    jz .repeat
    ; litteral r8 octets
    mov rax,[rbp+RL_POS]
    add rax,r8
    cmp rax,[rbp+RL_END]
    ja .bad
    cmp qword [rbp+RL_DSTPTR],0
    je .litdone
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov rdi,[rbp+RL_DSTPTR]
    mov rcx,r8
    rep movsb
    mov [rbp+RL_DSTPTR],rdi
.litdone:
    add [rbp+RL_POS],r8
    jmp .advance
.repeat:
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae .bad
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    cmp qword [rbp+RL_DSTPTR],0
    je .advance
    mov rdi,[rbp+RL_DSTPTR]
    mov rcx,r8
    rep stosb
    mov [rbp+RL_DSTPTR],rdi
.advance:
    sub [rbp+RL_DSTREM],r8
    add [rbp+RL_TMP],r8
    jmp .loop
.ok:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; ---------------------------------------------------------------- rendu ST
; RRenderST : ecran Atari a [RL_SRCPTR] (pointeur absolu), [RL_W],
; [RL_H], [RL_PLANES], [RL_LAYOUT] 0 = mots entrelaces (ligne 160 o),
; 1 = plan par plan dans la ligne (PC deplie, ligne 160 o),
; 2 = plan par plan dans l'image (SPC/SPS, 199 lignes de 40 o/plan),
; 3 = bandes verticales SPS. Palette locale deja remplie (layout 2/3
; non utilises ici : Spectrum a son propre rendu). Sortie a
; [RL_OUTCUR], avancee. Preserve rbx,r12-r15.
RRenderST:
    mov qword [rbp+RL_Y],0
.yloop:
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_H]
    jae .done
    mov qword [rbp+RL_X],0
.xloop:
    mov rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    jae .ynext
    ; indice depuis les plans
    xor r10d,r10d               ; indice
    mov qword [rbp+RL_I],0      ; plan
.plane:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_PLANES]
    jae .pixel
    ; offset du mot dans l'ecran
    mov rax,[rbp+RL_W]
    imul rax,[rbp+RL_PLANES]
    shr rax,3                   ; octets par ligne ecran
    imul rax,[rbp+RL_Y]
    cmp qword [rbp+RL_LAYOUT],1
    je .layout1
    mov rcx,[rbp+RL_X]
    shr rcx,4                   ; groupe
    imul rcx,[rbp+RL_PLANES]
    add rcx,[rbp+RL_I]
    lea rax,[rax+rcx*2]
    jmp .word
.layout1:
    mov rcx,[rbp+RL_W]
    shr rcx,3                   ; octets par plan-ligne
    imul rcx,[rbp+RL_I]
    add rax,rcx
    mov rcx,[rbp+RL_X]
    shr rcx,4
    lea rax,[rax+rcx*2]
.word:
    add rax,[rbp+RL_SRCPTR]
    movzx eax,word [rax]
    xchg al,ah                  ; BE
    mov rcx,[rbp+RL_X]
    and ecx,15
    mov edx,15
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov rcx,[rbp+RL_I]
    shl eax,cl
    or r10d,eax
    inc qword [rbp+RL_I]
    jmp .plane
.pixel:
    lea rdx,[rbp-1536]
    mov eax,r10d
    mov edx,[rdx+rax*4]
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RL_Y]
    jmp .yloop
.done:
    ret

; RSTDims : [RL_RES] 0/1/2 -> [RL_W],[RL_H],[RL_PLANES]
RSTDims:
    cmp qword [rbp+RL_RES],0
    je .low
    cmp qword [rbp+RL_RES],1
    je .med
    mov qword [rbp+RL_W],640
    mov qword [rbp+RL_H],400
    mov qword [rbp+RL_PLANES],1
    ret
.low:
    mov qword [rbp+RL_W],320
    mov qword [rbp+RL_H],200
    mov qword [rbp+RL_PLANES],4
    ret
.med:
    mov qword [rbp+RL_W],640
    mov qword [rbp+RL_H],200
    mov qword [rbp+RL_PLANES],2
    ret

; RMonoPolarity : res 2, mot palette 0 a l'offset [RL_AUX1] :
; palette[0]/[1] = blanc/noir si bit0 pose, noir/blanc sinon.
RMonoPolarity:
    mov rax,[rbp+RL_AUX1]
    call RBE16
    test eax,1
    jz .inv
    xor eax,eax
    mov edx,0xFFFFFFFF
    call RSetPal
    mov eax,1
    mov edx,0xFF000000
    call RSetPal
    ret
.inv:
    xor eax,eax
    mov edx,0xFF000000
    call RSetPal
    mov eax,1
    mov edx,0xFFFFFFFF
    call RSetPal
    ret

; ---------------------------------------------------------------- DEGAS/NEO
RDoNeo:
    cmp r14,32128
    jb RetroCore.fail
    xor eax,eax
    call RBE16
    test eax,eax
    jnz RetroCore.fail
    mov eax,2
    call RBE16
    cmp eax,2
    ja RetroCore.fail
    mov [rbp+RL_RES],rax
    call RSTDims
    mov qword [rbp+RL_WORKNEED],0
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_AUX1],4   ; palette
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .render
    call RMonoPolarity
.render:
    lea rax,[rbx+128]
    mov [rbp+RL_SRCPTR],rax
    mov qword [rbp+RL_LAYOUT],0
    call RRenderST
    mov eax,1
    jmp RetroCore.ret

RDoDegas:
    cmp r14,34
    jb RetroCore.fail
    xor eax,eax
    call RBE16                  ; mot resolution
    mov [rbp+RL_AUX2],rax
    and eax,3
    cmp eax,2
    ja RetroCore.fail
    mov [rbp+RL_RES],rax
    ; coherence contexte / compression / resolution
    mov rax,[rbp+RL_CTX]
    cmp rax,30
    je .auto
    cmp rax,3
    jbe .wantraw
    ; PC1..3 : bit15 exige, res = ctx-4
    test qword [rbp+RL_AUX2],0x8000
    jz RetroCore.fail
    sub rax,4
    cmp rax,[rbp+RL_RES]
    jne RetroCore.fail
    jmp .dims
.wantraw:
    test qword [rbp+RL_AUX2],0x8000
    jnz RetroCore.fail
    dec rax
    cmp rax,[rbp+RL_RES]
    jne RetroCore.fail
    jmp .dims
.auto:
    mov rax,[rbp+RL_RES]
    test qword [rbp+RL_AUX2],0x8000
    jz .autoraw
    add rax,3
.autoraw:
    inc rax
    mov [rbp+RL_CTX],rax
    call RSetDetail
.dims:
    call RSTDims
    test qword [rbp+RL_AUX2],0x8000
    jnz .pc
    ; brut
    cmp r14,32034
    jb RetroCore.fail
    mov qword [rbp+RL_WORKNEED],0
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_AUX1],2
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .rawrender
    call RMonoPolarity
.rawrender:
    lea rax,[rbx+34]
    mov [rbp+RL_SRCPTR],rax
    mov qword [rbp+RL_LAYOUT],0
    call RRenderST
    mov eax,1
    jmp RetroCore.ret
.pc:
    mov qword [rbp+RL_WORKNEED],32000
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_AUX1],2
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .expand
    call RMonoPolarity
.expand:
    mov qword [rbp+RL_POS],34
    mov [rbp+RL_END],r14
    mov rax,[r15+INF_WORKPTR]
    mov [rbp+RL_DSTPTR],rax
    mov qword [rbp+RL_DSTREM],32000
    mov qword [rbp+RL_MODE],0   ; PackBits
    mov qword [rbp+RL_BOUND],40
    call RExpand
    mov qword [rbp+RL_BOUND],0
    test eax,eax
    jz RetroCore.fail
    mov rax,[r15+INF_WORKPTR]
    mov [rbp+RL_SRCPTR],rax
    mov qword [rbp+RL_LAYOUT],1
    call RRenderST
    mov eax,1
    jmp RetroCore.ret

; ---------------------------------------------------------------- Spectrum
; RValidateSpectrum : [RL_MODE] 1=SPC 2=SPS ; en-tete deja plausible.
; Verifie expansion exacte des pixels et consommation des palettes.
; Retour eax 1/0. Ne touche ni sortie ni work.
RValidateSpectrum:
    mov eax,4
    call RBE32
    mov [rbp+RL_AUX1],rax       ; data_len
    mov eax,8
    call RBE32
    mov [rbp+RL_AUX2],rax       ; pal_len
    mov rax,[rbp+RL_AUX1]
    add rax,[rbp+RL_AUX2]
    add rax,12
    cmp rax,r14
    ja .bad
    cmp qword [rbp+RL_AUX1],0
    je .bad
    cmp qword [rbp+RL_AUX2],0
    je .bad
    mov qword [rbp+RL_POS],12
    mov rax,[rbp+RL_AUX1]
    add rax,12
    mov [rbp+RL_END],rax
    mov qword [rbp+RL_DSTPTR],0
    mov qword [rbp+RL_DSTREM],31840
    mov qword [rbp+RL_BOUND],0
    call RExpand
    test eax,eax
    jz .bad
    ; le flux pixels peut avoir un reliquat ? non : consommation
    ; exacte exigee pour lever l'ambiguite SPC/SPS au sniff ; en
    ; entree par format, RDoSpectrum tolere le reliquat.
    cmp qword [rbp+RL_SAVECTX],1
    je .pal
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jne .bad
.pal:
    cmp qword [rbp+RL_MODE],1
    je .palspc
    jmp .palsps
.palspc:
    mov rax,[rbp+RL_AUX1]
    add rax,12
    mov [rbp+RL_POS],rax
    add rax,[rbp+RL_AUX2]
    mov [rbp+RL_END],rax
    mov qword [rbp+RL_I],0      ; groupe
.gloop:
    cmp qword [rbp+RL_I],597
    jae .gdone
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja .bad
    mov rax,[rbp+RL_POS]
    call RBE16
    mov [rbp+RL_TMP],rax        ; masque
    add qword [rbp+RL_POS],2
    mov qword [rbp+RL_J],0
.bloop:
    cmp qword [rbp+RL_J],16
    jae .gnext
    mov rax,[rbp+RL_TMP]
    mov rcx,[rbp+RL_J]
    shr rax,cl
    test eax,1
    jz .bnext
    add qword [rbp+RL_POS],2
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    ja .bad
.bnext:
    inc qword [rbp+RL_J]
    jmp .bloop
.gnext:
    inc qword [rbp+RL_I]
    jmp .gloop
.gdone:
    cmp qword [rbp+RL_SAVECTX],1
    je .ok
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jne .bad
    jmp .ok
.palsps:
    ; flux de bits : 597 groupes, masque 14 bits + 9 bits/couleur
    mov qword [rbp+RL_BITPOS],0
    mov qword [rbp+RL_I],0
.sloop:
    cmp qword [rbp+RL_I],597
    jae .sdone
    mov qword [rbp+RL_J],0
    mov qword [rbp+RL_TMP],0    ; couleurs posees
.mloop:
    cmp qword [rbp+RL_J],14
    jae .mdone
    call RSpsBit
    cmp eax,-1
    je .bad
    add [rbp+RL_TMP],rax
    inc qword [rbp+RL_J]
    jmp .mloop
.mdone:
    mov rax,[rbp+RL_TMP]
    imul rax,9
    add [rbp+RL_BITPOS],rax
    mov rax,[rbp+RL_AUX2]
    shl rax,3
    cmp [rbp+RL_BITPOS],rax
    ja .bad
    inc qword [rbp+RL_I]
    jmp .sloop
.sdone:
    cmp qword [rbp+RL_SAVECTX],1
    je .ok
    ; reliquat < 1 octet de bourrage (+ bit d'ordre dans le dernier)
    mov rax,[rbp+RL_BITPOS]
    add rax,7
    shr rax,3
    mov rdx,[rbp+RL_AUX2]
    sub rdx,rax
    cmp rdx,1
    ja .bad
.ok:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; RSpsBit : bit suivant du flux palette SPS (MSB d'abord), base =
; 12+data_len ([RL_AUX1]). Retour eax 0/1 ou -1 si hors flux.
RSpsBit:
    mov rax,[rbp+RL_AUX2]
    shl rax,3
    cmp [rbp+RL_BITPOS],rax
    jae .bad
    mov rax,[rbp+RL_BITPOS]
    mov rcx,rax
    shr rax,3
    add rax,[rbp+RL_AUX1]
    add rax,12
    movzx eax,byte [rbx+rax]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    inc qword [rbp+RL_BITPOS]
    ret
.bad:
    mov eax,-1
    ret

; RSpsBits : ecx nombre de bits -> eax valeur, ou -1.
RSpsBits:
    xor r8d,r8d
    mov r9d,ecx
.loop:
    test r9d,r9d
    jz .done
    push r8
    push r9
    call RSpsBit
    pop r9
    pop r8
    cmp eax,-1
    je .bad
    shl r8d,1
    or r8d,eax
    dec r9d
    jmp .loop
.done:
    mov eax,r8d
    ret
.bad:
    mov eax,-1
    ret

RDoSpectrum:
    mov qword [rbp+RL_W],320
    mov qword [rbp+RL_H],199
    mov qword [rbp+RL_PLANES],4
    cmp qword [rbp+RL_CTX],10
    je .spu
    ; SPC / SPS
    cmp r14,12
    jb RetroCore.fail
    cmp dword [rbx],0x00005053
    jne RetroCore.fail
    mov eax,8
    cmp qword [rbp+RL_CTX],9
    jne .mode
    mov eax,2
    jmp .modeset
.mode:
    mov eax,1
.modeset:
    mov [rbp+RL_MODE],rax
    mov qword [rbp+RL_SAVECTX],1 ; tolerance reliquat en entree directe
    call RValidateSpectrum
    mov qword [rbp+RL_SAVECTX],0
    test eax,eax
    jz RetroCore.fail
    mov qword [rbp+RL_WORKNEED],50944
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    ; expansion pixels -> work
    mov qword [rbp+RL_POS],12
    mov rax,[rbp+RL_AUX1]
    add rax,12
    mov [rbp+RL_END],rax
    mov rax,[r15+INF_WORKPTR]
    mov [rbp+RL_DSTPTR],rax
    mov qword [rbp+RL_DSTREM],31840
    mov qword [rbp+RL_BOUND],0
    call RExpand
    test eax,eax
    jz RetroCore.fail
    ; palettes -> work+31840 (mots valeurs, 597*16)
    mov rax,[r15+INF_WORKPTR]
    add rax,31840
    mov [rbp+RL_DSTPTR],rax
    cmp qword [rbp+RL_MODE],1
    je .palspc
    jmp .palsps
.palspc:
    mov rax,[rbp+RL_AUX1]
    add rax,12
    mov [rbp+RL_POS],rax
    mov qword [rbp+RL_I],0
.gloop:
    cmp qword [rbp+RL_I],597
    jae .render
    mov rax,[rbp+RL_POS]
    call RBE16
    mov [rbp+RL_TMP],rax
    add qword [rbp+RL_POS],2
    mov qword [rbp+RL_J],0
.bloop:
    cmp qword [rbp+RL_J],16
    jae .gnext
    xor eax,eax
    mov rdx,[rbp+RL_TMP]
    mov rcx,[rbp+RL_J]
    shr rdx,cl
    test edx,1
    jz .store
    mov rax,[rbp+RL_POS]
    call RBE16
    add qword [rbp+RL_POS],2
.store:
    mov rdx,[rbp+RL_DSTPTR]
    mov [rdx],ax
    add qword [rbp+RL_DSTPTR],2
    inc qword [rbp+RL_J]
    jmp .bloop
.gnext:
    inc qword [rbp+RL_I]
    jmp .gloop
.palsps:
    mov qword [rbp+RL_BITPOS],0
    mov qword [rbp+RL_I],0
.sloop:
    cmp qword [rbp+RL_I],597
    jae .render
    ; entree 0 noire
    mov rdx,[rbp+RL_DSTPTR]
    mov word [rdx],0
    ; masque 14 bits pour couleurs 1..14
    mov ecx,14
    call RSpsBits
    cmp eax,-1
    je RetroCore.fail
    mov [rbp+RL_TMP],rax        ; masque, bit13 = couleur 1
    mov qword [rbp+RL_J],1
.scloop:
    cmp qword [rbp+RL_J],15
    jae .scdone
    xor eax,eax
    mov rdx,[rbp+RL_TMP]
    mov rcx,14
    sub rcx,[rbp+RL_J]          ; position du bit
    shr rdx,cl
    test edx,1
    jz .scstore
    mov ecx,9
    call RSpsBits
    cmp eax,-1
    je RetroCore.fail
    ; eax = R3 G3 B3 -> mot 0RGB
    mov edx,eax
    shr edx,6
    and edx,7
    shl edx,8
    mov ecx,eax
    shr ecx,3
    and ecx,7
    shl ecx,4
    or edx,ecx
    and eax,7
    or edx,eax
    mov eax,edx
.scstore:
    mov rdx,[rbp+RL_DSTPTR]
    mov rcx,[rbp+RL_J]
    mov [rdx+rcx*2],ax
    inc qword [rbp+RL_J]
    jmp .scloop
.scdone:
    mov rdx,[rbp+RL_DSTPTR]
    mov word [rdx+30],0         ; couleur 15
    add qword [rbp+RL_DSTPTR],32
    inc qword [rbp+RL_I]
    jmp .sloop
.render:
    ; ordre pixels : SPC plan par plan ; SPS selon bit bas du
    ; dernier octet palette (1 = plan par plan, 0 = bandes)
    mov qword [rbp+RL_LAYOUT],2
    cmp qword [rbp+RL_MODE],1
    je .go
    mov rax,[rbp+RL_AUX1]
    add rax,[rbp+RL_AUX2]
    add rax,11                  ; dernier octet palette
    movzx eax,byte [rbx+rax]
    test eax,1
    jnz .go
    mov qword [rbp+RL_LAYOUT],3
.go:
    mov qword [rbp+RL_PALMODE],0
    call RRenderSpectrum
    mov eax,1
    jmp RetroCore.ret
.spu:
    cmp r14,51104
    jb RetroCore.fail
    mov qword [rbp+RL_WORKNEED],0
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_LAYOUT],0 ; entrelace, palettes dans le fichier
    mov qword [rbp+RL_PALMODE],0
    cmp dword [rbx],0x54494235  ; '5BIT' en LE
    jne .spumode
    mov qword [rbp+RL_PALMODE],2
    jmp .spugo
.spumode:
    ; detection STe sur les 9552 mots de palette : reutilise le
    ; scan 16 mots par ligne non ; scan complet simple ici.
    mov qword [rbp+RL_I],0
    mov qword [rbp+RL_TMP],0    ; vu STe
.spuloop:
    cmp qword [rbp+RL_I],9552
    jae .spudone
    mov rax,[rbp+RL_I]
    lea rax,[rax*2+32000]
    call RBE16
    test eax,0xF000
    jnz .spugo                  ; haut utilise : ST
    test eax,0x0888
    jz .spunext
    mov qword [rbp+RL_TMP],1
.spunext:
    inc qword [rbp+RL_I]
    jmp .spuloop
.spudone:
    mov rax,[rbp+RL_TMP]
    mov [rbp+RL_PALMODE],rax
.spugo:
    call RRenderSpectrum
    mov eax,1
    jmp RetroCore.ret

; RRenderSpectrum : [RL_LAYOUT] 0 SPU entrelace (pixels fichier+160,
; palettes fichier+32000 mots BE), 2 plan par plan (work), 3 bandes
; verticales SPS (work) ; palettes 2/3 en mots valeurs work+31840.
RRenderSpectrum:
    mov qword [rbp+RL_Y],0
.yloop:
    cmp qword [rbp+RL_Y],199
    jae .done
    mov qword [rbp+RL_X],0
.xloop:
    cmp qword [rbp+RL_X],320
    jae .ynext
    xor r10d,r10d               ; indice c
    mov qword [rbp+RL_I],0      ; plan
.plane:
    cmp qword [rbp+RL_I],4
    jae .bank
    cmp qword [rbp+RL_LAYOUT],0
    je .lay0
    cmp qword [rbp+RL_LAYOUT],3
    je .lay3
    ; layout 2 : plan*7960 + y*40 + groupe*2
    mov rax,[rbp+RL_I]
    imul rax,7960
    mov rcx,[rbp+RL_Y]
    imul rcx,40
    add rax,rcx
    mov rcx,[rbp+RL_X]
    shr rcx,4
    lea rax,[rax+rcx*2]
    add rax,[r15+INF_WORKPTR]
    movzx eax,word [rax]
    xchg al,ah
    jmp .bit
.lay3:
    ; ((plan*20+groupe)*2+moitie)*199 + y, octets haut puis bas
    mov rax,[rbp+RL_I]
    imul rax,20
    mov rcx,[rbp+RL_X]
    shr rcx,4
    add rax,rcx
    shl rax,1
    imul rax,199
    add rax,[rbp+RL_Y]
    add rax,[r15+INF_WORKPTR]
    movzx edx,byte [rax]        ; octet haut
    movzx eax,byte [rax+199]    ; octet bas
    shl edx,8
    or eax,edx
    jmp .bit
.lay0:
    mov rax,[rbp+RL_Y]
    imul rax,160
    mov rcx,[rbp+RL_X]
    shr rcx,4
    shl rcx,2
    add rcx,[rbp+RL_I]
    lea rax,[rax+rcx*2+160]
    movzx eax,word [rbx+rax]
    xchg al,ah
.bit:
    mov rcx,[rbp+RL_X]
    and ecx,15
    mov edx,15
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov rcx,[rbp+RL_I]
    shl eax,cl
    or r10d,eax
    inc qword [rbp+RL_I]
    jmp .plane
.bank:
    mov eax,r10d
    imul eax,10
    test r10d,1
    jz .even
    sub eax,5
    jmp .t
.even:
    inc eax
.t:
    ; eax = t ; banque selon x
    xor edx,edx                 ; banque 0
    cmp [rbp+RL_X],rax
    jb .entry
    mov edx,16
    add eax,160
    cmp [rbp+RL_X],rax
    jb .entry
    mov edx,32
.entry:
    add edx,r10d                ; entree 0..47
    mov rax,[rbp+RL_Y]
    imul rax,48
    add rax,rdx                 ; index mot palette
    cmp qword [rbp+RL_LAYOUT],0
    je .palfile
    mov rcx,[r15+INF_WORKPTR]
    movzx eax,word [rcx+rax*2+31840]
    jmp .conv
.palfile:
    lea rax,[rax*2+32000]
    call RBE16
.conv:
    call RAtariWord
    mov rdx,[rbp+RL_OUTCUR]
    mov [rdx],eax
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RL_Y]
    jmp .yloop
.done:
    ret

; ---------------------------------------------------------------- C64
; RC64Palette : palette Pepto figee -> palette locale (16 entrees)
RC64Palette:
    lea rsi,[RetroC64Pal]
    lea rdi,[rbp-1536]
    mov ecx,16
    rep movsd
    ret

; RRenderC64 : [RL_MODE] 0 hi-res, 1 multicolore ; offsets fichier
; [RL_AUX1] bitmap, [RL_AUX2] ecran, [RL_AUX3] couleur (multi),
; [RL_BG] fond (multi). 320x200, palette locale remplie.
RRenderC64:
    mov qword [rbp+RL_Y],0      ; cellule y 0..24
.cy:
    cmp qword [rbp+RL_Y],25
    jae .done
    mov qword [rbp+RL_X],0      ; cellule x 0..39
.cx:
    cmp qword [rbp+RL_X],40
    jae .cynext
    mov rax,[rbp+RL_Y]
    imul rax,40
    add rax,[rbp+RL_X]
    mov [rbp+RL_TMP],rax        ; index cellule
    add rax,[rbp+RL_AUX2]
    movzx eax,byte [rbx+rax]
    mov [rbp+RL_TMP2],rax       ; ecran
    cmp qword [rbp+RL_MODE],1
    jne .rows
    mov rax,[rbp+RL_TMP]
    add rax,[rbp+RL_AUX3]
    movzx eax,byte [rbx+rax]
    and eax,15
    mov [rbp+RL_OFF2],rax       ; couleur RAM
.rows:
    mov qword [rbp+RL_I],0      ; ligne dans cellule
.row:
    cmp qword [rbp+RL_I],8
    jae .cxnext
    mov rax,[rbp+RL_TMP]
    shl rax,3
    add rax,[rbp+RL_I]
    add rax,[rbp+RL_AUX1]
    movzx eax,byte [rbx+rax]
    mov [rbp+RL_J],rax          ; octet bitmap (reutilise J)
    ; position sortie : ((cy*8+i)*320 + cx*8)*4
    mov rax,[rbp+RL_Y]
    shl rax,3
    add rax,[rbp+RL_I]
    imul rax,320
    mov rcx,[rbp+RL_X]
    shl rcx,3
    add rax,rcx
    shl rax,2
    add rax,[r15+INF_OUTPTR]
    mov [rbp+RL_OUTCUR],rax
    cmp qword [rbp+RL_MODE],1
    je .multi
    ; hi-res : 8 bits
    mov qword [rbp+RL_AUX4],0
.hbit:
    cmp qword [rbp+RL_AUX4],8
    jae .rownext
    mov rax,[rbp+RL_J]
    mov rcx,7
    sub rcx,[rbp+RL_AUX4]
    shr rax,cl
    and eax,1
    mov rdx,[rbp+RL_TMP2]
    test eax,eax
    jz .hlow
    shr rdx,4
    jmp .hcol
.hlow:
    and edx,15
.hcol:
    and edx,15
    lea rax,[rbp-1536]
    mov edx,[rax+rdx*4]
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_AUX4]
    jmp .hbit
.multi:
    ; 4 paires, pixel double
    mov qword [rbp+RL_AUX4],0
.mpair:
    cmp qword [rbp+RL_AUX4],4
    jae .rownext
    mov rax,[rbp+RL_J]
    mov rcx,3
    sub rcx,[rbp+RL_AUX4]
    shl rcx,1
    shr rax,cl
    and eax,3
    cmp eax,0
    je .mbg
    cmp eax,1
    je .mhi
    cmp eax,2
    je .mlo
    mov rdx,[rbp+RL_OFF2]
    jmp .mcol
.mbg:
    mov rdx,[rbp+RL_BG]
    jmp .mcol
.mhi:
    mov rdx,[rbp+RL_TMP2]
    shr rdx,4
    jmp .mcol
.mlo:
    mov rdx,[rbp+RL_TMP2]
.mcol:
    and edx,15
    lea rax,[rbp-1536]
    mov edx,[rax+rdx*4]
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    mov [rax+4],edx
    add qword [rbp+RL_OUTCUR],8
    inc qword [rbp+RL_AUX4]
    jmp .mpair
.rownext:
    inc qword [rbp+RL_I]
    jmp .row
.cxnext:
    inc qword [rbp+RL_X]
    jmp .cx
.cynext:
    inc qword [rbp+RL_Y]
    jmp .cy
.done:
    ret

; RC64Setup : dims 320x200, work 0, palette ; retour via RInitDims
RC64Setup:
    mov qword [rbp+RL_W],320
    mov qword [rbp+RL_H],200
    mov qword [rbp+RL_WORKNEED],0
    call RInitDims
    cmp eax,1
    jne .ret
    call RC64Palette
    mov eax,1
.ret:
    ret

RDoKoala:
    ; 10003 (charge), 10001 (sans), 10004 (extra) ; base = len-10001
    cmp r14,10001
    je .sizeok
    cmp r14,10003
    je .sizeok
    cmp r14,10004
    jne RetroCore.fail
.sizeok:
    mov rax,r14
    sub rax,10001
    mov [rbp+RL_AUX1],rax       ; bitmap
    add rax,8000
    mov [rbp+RL_AUX2],rax       ; ecran
    add rax,1000
    mov [rbp+RL_AUX3],rax       ; couleur
    add rax,1000
    movzx eax,byte [rbx+rax]
    and eax,15
    mov [rbp+RL_BG],rax
    call RC64Setup
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_MODE],1
    call RRenderC64
    mov eax,1
    jmp RetroCore.ret

RDoDoodle:
    cmp r14,9218
    je .padded
    cmp r14,9026
    je .padded
    cmp r14,9002
    je .compact
    jmp RetroCore.fail
.padded:
    mov qword [rbp+RL_AUX2],2   ; ecran
    mov qword [rbp+RL_AUX1],1026 ; bitmap
    jmp .go
.compact:
    mov qword [rbp+RL_AUX2],2
    mov qword [rbp+RL_AUX1],1002
.go:
    call RC64Setup
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_MODE],0
    call RRenderC64
    mov eax,1
    jmp RetroCore.ret

RDoArt:
    cmp r14,9009
    je .std
    cmp r14,9002
    je .std
    jmp RetroCore.fail
.std:
    mov qword [rbp+RL_AUX1],2   ; bitmap
    mov qword [rbp+RL_AUX2],8002 ; ecran
    call RC64Setup
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_MODE],0
    call RRenderC64
    mov eax,1
    jmp RetroCore.ret

RDoAdvArt:
    cmp r14,10018
    jne RetroCore.fail
    mov qword [rbp+RL_AUX1],2
    mov qword [rbp+RL_AUX2],8002
    mov qword [rbp+RL_AUX3],9018
    movzx eax,byte [rbx+9003]
    and eax,15
    mov [rbp+RL_BG],rax
    call RC64Setup
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_MODE],1
    call RRenderC64
    mov eax,1
    jmp RetroCore.ret

RDoArtAuto:
    cmp r14,10018
    je .adv
    mov qword [rbp+RL_CTX],13
    call RSetDetail
    jmp RDoArt
.adv:
    mov qword [rbp+RL_CTX],14
    call RSetDetail
    jmp RDoAdvArt

RDoC64Auto:
    call RSniffC64
    test eax,eax
    jz RetroCore.fail
    mov [rbp+RL_CTX],rax
    call RSetDetail
    cmp eax,11
    je RDoKoala
    cmp eax,12
    je RDoDoodle
    cmp eax,13
    je RDoArt
    jmp RDoAdvArt

; ---------------------------------------------------------------- FLI/FLC
RDoFli:
    cmp r14,128
    jb RetroCore.fail
    mov eax,4
    call RLE16
    cmp eax,0xAF11
    je .fli
    cmp eax,0xAF12
    je .flc
    jmp RetroCore.fail
.fli:
    mov qword [rbp+RL_CTX],15
    jmp .hdr
.flc:
    mov qword [rbp+RL_CTX],16
.hdr:
    call RSetDetail
    mov eax,8
    call RLE16
    mov [rbp+RL_W],rax
    mov eax,10
    call RLE16
    mov [rbp+RL_H],rax
    mov eax,12
    call RLE16                  ; profondeur
    cmp eax,8
    jne RetroCore.fail
    mov rax,[rbp+RL_W]
    imul rax,[rbp+RL_H]
    mov [rbp+RL_WORKNEED],rax   ; canevas d'indices
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    ; canevas a zero, palette noire opaque
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_WORKNEED]
    xor eax,eax
    rep stosb
    lea rdi,[rbp-1536]
    mov ecx,256
    mov eax,0xFF000000
    rep stosd
    mov qword [rbp+RL_POS],128  ; chunk courant
.toploop:
    mov rax,[rbp+RL_POS]
    add rax,6
    cmp rax,r14
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE32                  ; taille chunk
    mov [rbp+RL_AUX1],rax
    cmp rax,6
    jb RetroCore.fail
    add rax,[rbp+RL_POS]
    cmp rax,r14
    ja RetroCore.fail
    mov [rbp+RL_FRAMEEND],rax
    mov rax,[rbp+RL_POS]
    add rax,4
    call RLE16                  ; type
    cmp eax,0xF1FA
    je .frame
    cmp eax,0xF5FA
    je .frame
    ; PREFIX ou inconnu : sauter
    mov rax,[rbp+RL_FRAMEEND]
    mov [rbp+RL_POS],rax
    jmp .toploop
.frame:
    cmp qword [rbp+RL_AUX1],16
    jb RetroCore.fail
    mov rax,[rbp+RL_POS]
    add rax,6
    call RLE16                  ; nombre de sous-chunks
    mov [rbp+RL_AUX2],rax
    mov rax,[rbp+RL_POS]
    add rax,16
    mov [rbp+RL_POS],rax        ; sous-chunk courant
    mov qword [rbp+RL_I],0
.subloop:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_AUX2]
    jae .render
    mov rax,[rbp+RL_POS]
    add rax,6
    cmp rax,[rbp+RL_FRAMEEND]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE32
    mov [rbp+RL_AUX3],rax       ; taille sous-chunk
    cmp rax,6
    jb RetroCore.fail
    add rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_FRAMEEND]
    ja RetroCore.fail
    mov [rbp+RL_END],rax        ; fin sous-chunk
    mov rax,[rbp+RL_POS]
    add rax,4
    call RLE16
    mov [rbp+RL_AUX4],rax       ; type sous-chunk
    add qword [rbp+RL_POS],6    ; donnees
    cmp eax,4
    je .color256
    cmp eax,11
    je .color64
    cmp eax,13
    je .black
    cmp eax,16
    je .copy
    cmp eax,15
    je .brun
    cmp eax,12
    je .lc
    cmp eax,7
    je .ss2
    jmp .subnext                ; PSTAMP/inconnu : sauter
.subnext:
    mov rax,[rbp+RL_END]
    mov [rbp+RL_POS],rax
    inc qword [rbp+RL_I]
    jmp .subloop
.render:
    ; canevas -> BGRA via palette
    mov qword [rbp+RL_I],0
    mov rax,[rbp+RL_W]
    imul rax,[rbp+RL_H]
    mov [rbp+RL_TMP],rax
.rloop:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_TMP]
    jae .ok
    mov rcx,[r15+INF_WORKPTR]
    movzx eax,byte [rcx+rax]
    lea rdx,[rbp-1536]
    mov edx,[rdx+rax*4]
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_I]
    jmp .rloop
.ok:
    mov eax,1
    jmp RetroCore.ret

.color64:
    mov qword [rbp+RL_MODE],6
    jmp .color
.color256:
    mov qword [rbp+RL_MODE],8
.color:
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE16                  ; paquets
    mov [rbp+RL_J],rax
    add qword [rbp+RL_POS],2
    mov qword [rbp+RL_X],0      ; index couleur
    mov qword [rbp+RL_Y],0      ; paquet
.cpacket:
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_J]
    jae .subnext
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    movzx eax,byte [rbx+rax]
    add [rbp+RL_X],rax          ; skip
    mov rax,[rbp+RL_POS]
    movzx eax,byte [rbx+rax+1]
    test eax,eax
    jnz .ccount
    mov eax,256
.ccount:
    mov [rbp+RL_TMP],rax        ; nombre a changer
    add qword [rbp+RL_POS],2
    mov rax,[rbp+RL_X]
    add rax,[rbp+RL_TMP]
    cmp rax,256
    ja RetroCore.fail
    mov rax,[rbp+RL_TMP]
    imul rax,3
    add rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov qword [rbp+RL_TMP2],0
.cloop:
    mov rax,[rbp+RL_TMP2]
    cmp rax,[rbp+RL_TMP]
    jae .cnext
    mov rax,[rbp+RL_POS]
    movzx r8d,byte [rbx+rax]    ; R
    movzx r9d,byte [rbx+rax+1]  ; G
    movzx r10d,byte [rbx+rax+2] ; B
    cmp qword [rbp+RL_MODE],6
    jne .cpack
    and r8d,63
    mov eax,r8d
    shl eax,2
    shr r8d,4
    or r8d,eax
    and r9d,63
    mov eax,r9d
    shl eax,2
    shr r9d,4
    or r9d,eax
    and r10d,63
    mov eax,r10d
    shl eax,2
    shr r10d,4
    or r10d,eax
.cpack:
    mov eax,r8d
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,r10d
    or eax,0xFF000000
    lea rdx,[rbp-1536]
    mov rcx,[rbp+RL_X]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RL_X]
    add qword [rbp+RL_POS],3
    inc qword [rbp+RL_TMP2]
    jmp .cloop
.cnext:
    inc qword [rbp+RL_Y]
    jmp .cpacket

.black:
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_WORKNEED]
    xor eax,eax
    rep stosb
    jmp .subnext

.copy:
    mov rax,[rbp+RL_WORKNEED]
    add rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_WORKNEED]
    rep movsb
    jmp .subnext

.brun:
    mov qword [rbp+RL_Y],0
.brow:
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_H]
    jae .subnext
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae RetroCore.fail
    inc qword [rbp+RL_POS]      ; compte de paquets, ignore
    mov qword [rbp+RL_X],0
.bpacket:
    mov rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    jae .brownext
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae RetroCore.fail
    mov rax,[rbp+RL_POS]
    movsx rax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    test rax,rax
    jz RetroCore.fail
    js .blit
    ; repete rax fois l'octet suivant
    mov [rbp+RL_TMP],rax
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_TMP]
    rep stosb
    mov rax,[rbp+RL_TMP]
    add [rbp+RL_X],rax
    jmp .bpacket
.blit:
    neg rax
    mov [rbp+RL_TMP],rax
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    add rax,[rbp+RL_TMP]
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_TMP]
    rep movsb
    mov rax,[rbp+RL_TMP]
    add [rbp+RL_POS],rax
    add [rbp+RL_X],rax
    jmp .bpacket
.brownext:
    inc qword [rbp+RL_Y]
    jmp .brow

.lc:
    mov rax,[rbp+RL_POS]
    add rax,4
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE16
    mov [rbp+RL_Y],rax          ; premiere ligne
    mov rax,[rbp+RL_POS]
    add rax,2
    call RLE16
    mov [rbp+RL_J],rax          ; lignes changees
    add qword [rbp+RL_POS],4
    mov rax,[rbp+RL_Y]
    add rax,[rbp+RL_J]
    cmp rax,[rbp+RL_H]
    ja RetroCore.fail
    mov qword [rbp+RL_TMP2],0   ; ligne i
.lrow:
    mov rax,[rbp+RL_TMP2]
    cmp rax,[rbp+RL_J]
    jae .subnext
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    mov [rbp+RL_AUX4],rax       ; paquets (AUX4 libre ici)
    inc qword [rbp+RL_POS]
    mov qword [rbp+RL_X],0
    mov qword [rbp+RL_TMP],0    ; paquet i
.lpacket:
    mov rax,[rbp+RL_TMP]
    cmp rax,[rbp+RL_AUX4]
    jae .lrownext
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    movzx eax,byte [rbx+rax]
    add [rbp+RL_X],rax          ; skip
    mov rax,[rbp+RL_POS]
    movsx rax,byte [rbx+rax+1]
    add qword [rbp+RL_POS],2
    test rax,rax
    jz .lnext                   ; saut seul
    js .lrep
    ; litteral rax octets
    mov [rbp+RL_AUX3],rax
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    add rax,[rbp+RL_AUX3]
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_AUX3]
    rep movsb
    mov rax,[rbp+RL_AUX3]
    add [rbp+RL_POS],rax
    add [rbp+RL_X],rax
    jmp .lnext
.lrep:
    neg rax
    mov [rbp+RL_AUX3],rax
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    cmp rax,[rbp+RL_END]
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_AUX3]
    rep stosb
    mov rax,[rbp+RL_AUX3]
    add [rbp+RL_X],rax
.lnext:
    cmp qword [rbp+RL_X],0
    jl RetroCore.fail
    mov rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    inc qword [rbp+RL_TMP]
    jmp .lpacket
.lrownext:
    inc qword [rbp+RL_Y]
    inc qword [rbp+RL_TMP2]
    jmp .lrow

.ss2:
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE16
    mov [rbp+RL_J],rax          ; lignes changees
    add qword [rbp+RL_POS],2
    mov qword [rbp+RL_Y],0
    mov qword [rbp+RL_TMP2],0   ; ligne i
.srow:
    mov rax,[rbp+RL_TMP2]
    cmp rax,[rbp+RL_J]
    jae .subnext
.sop:
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    call RLE16
    add qword [rbp+RL_POS],2
    test eax,0x8000
    jz .spackets
    test eax,0x4000
    jnz .sskip
    ; dernier pixel de la ligne courante
    mov rcx,[rbp+RL_Y]
    cmp rcx,[rbp+RL_H]
    jae RetroCore.fail
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_W]
    dec rcx
    add rcx,[r15+INF_WORKPTR]
    mov [rcx],al
    jmp .sop
.sskip:
    mov edx,65536
    sub edx,eax
    add [rbp+RL_Y],rdx
    cmp qword [rbp+RL_Y],65535
    ja RetroCore.fail
    jmp .sop
.spackets:
    mov [rbp+RL_AUX4],rax       ; nombre de paquets
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_H]
    jb .sgo
    ; saut final au-dela de l'image, tolere si aucun paquet et
    ; derniere ligne declaree
    cmp qword [rbp+RL_AUX4],0
    jne RetroCore.fail
    mov rax,[rbp+RL_TMP2]
    inc rax
    cmp rax,[rbp+RL_J]
    jne RetroCore.fail
    jmp .subnext
.sgo:
    mov qword [rbp+RL_X],0
    mov qword [rbp+RL_TMP],0
.spacket:
    mov rax,[rbp+RL_TMP]
    cmp rax,[rbp+RL_AUX4]
    jae .srownext
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    movzx eax,byte [rbx+rax]
    add [rbp+RL_X],rax          ; skip en pixels
    mov rax,[rbp+RL_POS]
    movsx rax,byte [rbx+rax+1]
    add qword [rbp+RL_POS],2
    test rax,rax
    jz .snext                   ; saut seul
    js .srep
    ; copie rax mots
    lea rax,[rax*2]
    mov [rbp+RL_AUX3],rax       ; octets
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    add rax,[rbp+RL_AUX3]
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_AUX3]
    rep movsb
    mov rax,[rbp+RL_AUX3]
    add [rbp+RL_POS],rax
    add [rbp+RL_X],rax
    jmp .snext
.srep:
    neg rax
    lea rax,[rax*2]
    mov [rbp+RL_AUX3],rax
    add rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    mov rax,[rbp+RL_POS]
    add rax,2
    cmp rax,[rbp+RL_END]
    ja RetroCore.fail
    movzx eax,word [rbx+rax-2]
    add qword [rbp+RL_POS],2
    mov rdi,[r15+INF_WORKPTR]
    mov rcx,[rbp+RL_Y]
    imul rcx,[rbp+RL_W]
    add rcx,[rbp+RL_X]
    add rdi,rcx
    mov rcx,[rbp+RL_AUX3]
    shr rcx,1
    rep stosw
    mov rax,[rbp+RL_AUX3]
    add [rbp+RL_X],rax
.snext:
    mov rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    ja RetroCore.fail
    inc qword [rbp+RL_TMP]
    jmp .spacket
.srownext:
    inc qword [rbp+RL_Y]
    inc qword [rbp+RL_TMP2]
    jmp .srow

; ---------------------------------------------------------------- MacPaint
; RMacValidate : eax offset du data fork -> eax 1 si les 720 lignes
; PackBits de 72 o se deplient exactement dans len. Ne touche ni
; sortie ni work. (Validation seule, DSTPTR=0.)
RMacValidate:
    mov [rbp+RL_AUX1],rax
    lea rax,[rax+512]
    cmp rax,r14
    ja .bad
    mov [rbp+RL_POS],rax
    mov [rbp+RL_END],r14
    mov qword [rbp+RL_I],0
.row:
    cmp qword [rbp+RL_I],720
    jae .ok
    mov qword [rbp+RL_DSTPTR],0
    mov qword [rbp+RL_DSTREM],72
    mov qword [rbp+RL_MODE],0
    mov qword [rbp+RL_BOUND],0
    call RExpand
    test eax,eax
    jz .bad
    inc qword [rbp+RL_I]
    jmp .row
.ok:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

RDoMac:
    mov qword [rbp+RL_W],576
    mov qword [rbp+RL_H],720
    mov qword [rbp+RL_WORKNEED],0
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    ; candidats : MacBinary 128, nu 0, prefixe 512
    cmp r14,640
    jb .bare
    cmp byte [rbx],0
    jne .bare
    movzx eax,byte [rbx+1]
    cmp eax,1
    jb .bare
    cmp eax,63
    ja .bare
    cmp dword [rbx+65],0x47544E50
    jne .bare
    mov eax,128
    call .try
    test eax,eax
    jnz .wrapped
.bare:
    xor eax,eax
    call .try
    test eax,eax
    jnz .plain
    mov eax,512
    call .try
    test eax,eax
    jnz .wrapped
    mov qword [rbp+RL_CTX],17
    call RSetDetail
    jmp RetroCore.fail
.plain:
    mov qword [rbp+RL_CTX],17
    call RSetDetail
    mov eax,1
    jmp RetroCore.ret
.wrapped:
    mov qword [rbp+RL_CTX],18
    call RSetDetail
    mov eax,1
    jmp RetroCore.ret
; .try : eax offset data fork ; valide puis decode si valide.
; Retour eax 1/0. Respecte la longueur de fork MacBinary si offset
; 128 et longueur plausible (validation bornee au fork).
.try:
    mov [rbp+RL_AUX2],rax       ; offset
    mov [rbp+RL_END],r14
    cmp rax,128
    jne .tryval
    mov eax,83
    call RBE32                  ; longueur data fork
    test eax,eax
    jz .tryval
    lea rax,[rax+128]
    cmp rax,r14
    ja .tryval
    mov [rbp+RL_END],rax
.tryval:
    mov rax,[rbp+RL_AUX2]
    lea rax,[rax+512]
    cmp rax,[rbp+RL_END]
    ja .trybad
    mov [rbp+RL_POS],rax
    mov qword [rbp+RL_I],0
.tryrow:
    cmp qword [rbp+RL_I],720
    jae .trydecode
    mov qword [rbp+RL_DSTPTR],0
    mov qword [rbp+RL_DSTREM],72
    mov qword [rbp+RL_MODE],0
    mov qword [rbp+RL_BOUND],0
    call RExpand
    test eax,eax
    jz .trybad
    inc qword [rbp+RL_I]
    jmp .tryrow
.trydecode:
    mov rax,[rbp+RL_AUX2]
    lea rax,[rax+512]
    mov [rbp+RL_POS],rax
    mov qword [rbp+RL_Y],0
.drow:
    cmp qword [rbp+RL_Y],720
    jae .tryok
    lea rax,[rbp-2048]
    mov [rbp+RL_DSTPTR],rax
    mov qword [rbp+RL_DSTREM],72
    mov qword [rbp+RL_MODE],0
    call RExpand
    test eax,eax
    jz .trybad                  ; ne devrait pas arriver (valide)
    mov qword [rbp+RL_X],0
.dbyte:
    cmp qword [rbp+RL_X],72
    jae .drownext
    lea rax,[rbp-2048]
    add rax,[rbp+RL_X]
    movzx eax,byte [rax]
    mov [rbp+RL_TMP],rax
    mov qword [rbp+RL_I],0
.dbit:
    cmp qword [rbp+RL_I],8
    jae .dbytenext
    mov rax,[rbp+RL_TMP]
    mov rcx,7
    sub rcx,[rbp+RL_I]
    shr rax,cl
    and eax,1
    mov edx,0xFFFFFFFF          ; blanc
    test eax,eax
    jz .dput
    mov edx,0xFF000000          ; noir
.dput:
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_I]
    jmp .dbit
.dbytenext:
    inc qword [rbp+RL_X]
    jmp .dbyte
.drownext:
    inc qword [rbp+RL_Y]
    jmp .drow
.tryok:
    mov eax,1
    ret
.trybad:
    xor eax,eax
    ret

; ---------------------------------------------------------------- GEM IMG
RDoGem:
    call RGemPlausible
    test eax,eax
    jz RetroCore.fail
    mov eax,2
    call RBE16
    lea rax,[rax*2]
    mov [rbp+RL_POS],rax        ; debut donnees
    mov [rbp+RL_AUX1],rax       ; longueur en-tete octets
    mov eax,4
    call RBE16
    mov [rbp+RL_PLANES],rax
    mov eax,6
    call RBE16
    mov [rbp+RL_AUX2],rax       ; longueur motif
    mov eax,12
    call RBE16
    mov [rbp+RL_W],rax
    mov eax,14
    call RBE16
    mov [rbp+RL_H],rax
    cmp qword [rbp+RL_PLANES],8
    ja .packedctx
    mov qword [rbp+RL_CTX],19
    jmp .ctxdone
.packedctx:
    mov qword [rbp+RL_CTX],20
.ctxdone:
    call RSetDetail
    mov rax,[rbp+RL_W]
    add rax,7
    shr rax,3
    mov [rbp+RL_ROWBYTES],rax
    imul rax,[rbp+RL_PLANES]
    mov [rbp+RL_TMP],rax        ; octets par ligne
    lea rax,[rax*2]
    mov [rbp+RL_WORKNEED],rax
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    call RGemPalette
    mov rax,[rbp+RL_ROWBYTES]
    imul rax,[rbp+RL_PLANES]
    mov [rbp+RL_TMP],rax        ; octets par ligne (RInitDims ecrase TMP)
    mov qword [rbp+RL_CUROFF],0 ; ligne courante dans work
    mov qword [rbp+RL_Y],0
    mov qword [rbp+RL_I],0      ; position dans la ligne
    mov qword [rbp+RL_REPEAT],1
.yloop:
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_H]
    jae .ok
    cmp qword [rbp+RL_I],0
    jne .record
    ; replication verticale en debut de ligne ?
    mov rax,[rbp+RL_POS]
    add rax,4
    cmp rax,r14
    ja .record
    mov rax,[rbp+RL_POS]
    cmp byte [rbx+rax],0
    jne .record
    cmp byte [rbx+rax+1],0
    jne .record
    cmp byte [rbx+rax+2],0xFF
    jne .record
    movzx eax,byte [rbx+rax+3]
    test eax,eax
    jz RetroCore.fail
    mov [rbp+RL_REPEAT],rax
    add qword [rbp+RL_POS],4
    mov rax,[rbp+RL_Y]
    add rax,[rbp+RL_REPEAT]
    cmp rax,[rbp+RL_H]
    ja RetroCore.fail
.record:
    mov rax,[rbp+RL_POS]
    cmp rax,r14
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    test eax,eax
    jz .zero
    cmp eax,0x80
    je .literal
    ; course solide : compte bas 7 bits, FF si bit haut
    mov edx,eax
    and edx,0x7F
    mov [rbp+RL_AUX3],rdx       ; octets a emettre
    mov qword [rbp+RL_BG],0
    test eax,0x80
    jz .solid
    mov qword [rbp+RL_BG],0xFF
.solid:
    mov qword [rbp+RL_AUX4],0   ; genre 0 = solide
    jmp .emit
.zero:
    mov rax,[rbp+RL_POS]
    cmp rax,r14
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    test eax,eax
    jz .copyabove
    ; motif repete eax fois
    cmp qword [rbp+RL_AUX2],0
    je RetroCore.fail
    mov [rbp+RL_AUX3],rax
    mov rax,[rbp+RL_AUX3]
    imul rax,[rbp+RL_AUX2]
    mov [rbp+RL_AUX3],rax       ; octets produits
    mov rax,[rbp+RL_POS]
    add rax,[rbp+RL_AUX2]
    cmp rax,r14
    ja RetroCore.fail
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    lea rdi,[rbp-2048]          ; motif copie (<= 8 o)
    mov rcx,[rbp+RL_AUX2]
    rep movsb
    mov rax,[rbp+RL_AUX2]
    add [rbp+RL_POS],rax
    mov qword [rbp+RL_OFF2],0   ; phase du motif
    mov qword [rbp+RL_AUX4],2   ; genre 2 = motif
    jmp .emit
.copyabove:
    mov rax,[rbp+RL_POS]
    cmp rax,r14
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    cmp eax,0xFF
    je RetroCore.fail           ; replication verticale hors debut
    lea rax,[rax+1]
    mov [rbp+RL_AUX3],rax
    cmp qword [rbp+RL_Y],0
    je RetroCore.fail           ; pas de ligne du dessus
    mov qword [rbp+RL_AUX4],3   ; genre 3 = copie dessus
    jmp .emit
.literal:
    mov rax,[rbp+RL_POS]
    cmp rax,r14
    jae RetroCore.fail
    movzx eax,byte [rbx+rax]
    inc qword [rbp+RL_POS]
    test eax,eax
    jnz .litcount
    mov eax,256
.litcount:
    mov [rbp+RL_AUX3],rax
    mov rax,[rbp+RL_POS]
    mov [rbp+RL_OFF2],rax       ; source litterale
    add rax,[rbp+RL_AUX3]
    cmp rax,r14
    ja RetroCore.fail
    mov [rbp+RL_POS],rax
    mov qword [rbp+RL_AUX4],1   ; genre 1 = litteral
.emit:
    call RGemEmit
    test eax,eax
    jz RetroCore.fail
    jmp .yloop
.ok:
    mov eax,1
    jmp RetroCore.ret

; RGemEmit : emet [RL_AUX3] octets du genre [RL_AUX4] (0 solide
; [RL_BG], 1 litteral depuis [RL_OFF2], 2 motif en tampon ligne
; phase [RL_OFF2], 3 copie de la ligne du dessus) dans la ligne
; courante, en traversant les lignes si besoin (variante captures
; XIMG) ; chaque ligne complete est rendue [RL_REPEAT] fois.
; Retour eax 1/0.
RGemEmit:
.loop:
    cmp qword [rbp+RL_AUX3],0
    je .ok
    mov rax,[rbp+RL_Y]
    cmp rax,[rbp+RL_H]
    jae .bad                    ; enregistrement au-dela de l'image
    mov r8,[rbp+RL_TMP]
    sub r8,[rbp+RL_I]           ; place dans la ligne
    cmp r8,[rbp+RL_AUX3]
    jbe .chunk
    mov r8,[rbp+RL_AUX3]
.chunk:
    mov [rbp+RL_FRAMEEND],r8    ; chunk (preserve a travers rendu)
    cmp qword [rbp+RL_AUX4],0
    je .solid
    cmp qword [rbp+RL_AUX4],1
    je .literal
    cmp qword [rbp+RL_AUX4],2
    je .pattern
    ; copie dessus : autre moitie du work, meme position
    mov rsi,[r15+INF_WORKPTR]
    mov rax,[rbp+RL_TMP]
    sub rax,[rbp+RL_CUROFF]
    add rsi,rax
    add rsi,[rbp+RL_I]
    mov rdi,[r15+INF_WORKPTR]
    add rdi,[rbp+RL_CUROFF]
    add rdi,[rbp+RL_I]
    mov rcx,r8
    rep movsb
    jmp .advance
.solid:
    mov rdi,[r15+INF_WORKPTR]
    add rdi,[rbp+RL_CUROFF]
    add rdi,[rbp+RL_I]
    mov rax,[rbp+RL_BG]
    mov rcx,r8
    rep stosb
    jmp .advance
.literal:
    mov rsi,rbx
    add rsi,[rbp+RL_OFF2]
    mov rdi,[r15+INF_WORKPTR]
    add rdi,[rbp+RL_CUROFF]
    add rdi,[rbp+RL_I]
    mov rcx,r8
    rep movsb
    add [rbp+RL_OFF2],r8
    jmp .advance
.pattern:
    mov qword [rbp+RL_J],0
.patloop:
    mov rax,[rbp+RL_J]
    cmp rax,[rbp+RL_FRAMEEND]
    jae .advance
    lea rax,[rbp-2048]
    add rax,[rbp+RL_OFF2]
    movzx eax,byte [rax]
    mov rdi,[r15+INF_WORKPTR]
    add rdi,[rbp+RL_CUROFF]
    add rdi,[rbp+RL_I]
    add rdi,[rbp+RL_J]
    mov [rdi],al
    inc qword [rbp+RL_OFF2]
    mov rax,[rbp+RL_OFF2]
    cmp rax,[rbp+RL_AUX2]
    jb .patnext
    mov qword [rbp+RL_OFF2],0
.patnext:
    inc qword [rbp+RL_J]
    jmp .patloop
.advance:
    mov rax,[rbp+RL_FRAMEEND]
    add [rbp+RL_I],rax
    sub [rbp+RL_AUX3],rax
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_TMP]
    jb .loop
    ; ligne complete : rendue REPEAT fois, bascule courant/precedent
    mov qword [rbp+RL_J],0
.rloop:
    mov rax,[rbp+RL_J]
    cmp rax,[rbp+RL_REPEAT]
    jae .swap
    call RGemRenderLine
    inc qword [rbp+RL_J]
    jmp .rloop
.swap:
    mov rax,[rbp+RL_TMP]
    sub rax,[rbp+RL_CUROFF]
    mov [rbp+RL_CUROFF],rax
    mov rax,[rbp+RL_REPEAT]
    add [rbp+RL_Y],rax
    mov qword [rbp+RL_REPEAT],1
    mov qword [rbp+RL_I],0
    jmp .loop
.ok:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; RGemPalette : palette locale selon plans / XIMG / defaut documente.
RGemPalette:
    cmp qword [rbp+RL_PLANES],8
    ja .done                    ; packe : pas de palette
    cmp qword [rbp+RL_PLANES],1
    je .mono
    ; XIMG ?
    cmp qword [rbp+RL_AUX1],22
    jb .default
    cmp dword [rbx+16],0x474D4958 ; 'XIMG' en LE
    jne .default
    mov eax,20
    call RBE16                  ; format couleur
    test eax,eax
    jnz .default
    mov ecx,[rbp+RL_PLANES]
    mov eax,1
    shl eax,cl
    mov [rbp+RL_TMP2],rax       ; entrees
    imul rax,6
    add rax,22
    cmp rax,[rbp+RL_AUX1]
    ja .default
    mov qword [rbp+RL_I],0
.xloop:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_TMP2]
    jae .done
    ; triplet BE a 22+i*6, echelle arrondie /1000 bornee
    mov rax,[rbp+RL_I]
    imul rax,6
    add rax,22
    mov [rbp+RL_AUX3],rax
    call RBE16
    call RGemScale1000
    mov r8d,eax                 ; R
    mov rax,[rbp+RL_AUX3]
    add rax,2
    call RBE16
    call RGemScale1000
    mov r9d,eax                 ; G
    mov rax,[rbp+RL_AUX3]
    add rax,4
    call RBE16
    call RGemScale1000
    mov edx,eax                 ; B
    mov eax,r8d
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,edx
    or eax,0xFF000000
    lea rdx,[rbp-1536]
    mov rcx,[rbp+RL_I]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RL_I]
    jmp .xloop
.mono:
    xor eax,eax
    mov edx,0xFFFFFFFF
    call RSetPal
    mov eax,1
    mov edx,0xFF000000
    call RSetPal
    ret
.default:
    mov ecx,[rbp+RL_PLANES]
    mov eax,1
    shl eax,cl
    mov [rbp+RL_TMP2],rax
    cmp qword [rbp+RL_PLANES],3
    je .rgbi
    cmp qword [rbp+RL_PLANES],4
    je .rgbi
    ; rampe de gris reguliere
    mov qword [rbp+RL_I],0
.gloop:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_TMP2]
    jae .done
    mov rax,[rbp+RL_I]
    imul rax,255
    mov rcx,[rbp+RL_TMP2]
    dec rcx
    xor edx,edx
    div rcx                     ; niveau
    mov edx,eax
    shl eax,16
    mov ecx,edx
    shl ecx,8
    or eax,ecx
    or eax,edx
    or eax,0xFF000000
    lea rdx,[rbp-1536]
    mov rcx,[rbp+RL_I]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RL_I]
    jmp .gloop
.rgbi:
    mov qword [rbp+RL_I],0
.rloop:
    mov rax,[rbp+RL_I]
    cmp rax,[rbp+RL_TMP2]
    jae .done
    ; intensite = bit3 (0 si 3 plans)
    xor r10d,r10d
    cmp qword [rbp+RL_PLANES],4
    jne .chan
    mov rax,[rbp+RL_I]
    shr rax,3
    and eax,1
    mov r10d,eax
.chan:
    ; R bit0, G bit1, B bit2 : bit ? (int?255:170) : (int?85:0)
    mov rax,[rbp+RL_I]
    and eax,1
    call RGemChan
    mov r8d,eax
    mov rax,[rbp+RL_I]
    shr rax,1
    and eax,1
    call RGemChan
    mov r9d,eax
    mov rax,[rbp+RL_I]
    shr rax,2
    and eax,1
    call RGemChan
    mov edx,eax
    mov eax,r8d
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,edx
    or eax,0xFF000000
    lea rdx,[rbp-1536]
    mov rcx,[rbp+RL_I]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RL_I]
    jmp .rloop
.done:
    ret

; RGemChan : eax bit, r10d intensite -> eax niveau. Preserve r8-r10.
RGemChan:
    test eax,eax
    jz .off
    test r10d,r10d
    jz .mid
    mov eax,255
    ret
.mid:
    mov eax,170
    ret
.off:
    test r10d,r10d
    jz .zero
    mov eax,85
    ret
.zero:
    xor eax,eax
    ret

; RGemScale1000 : eax 0..1000 (borne) -> eax 0..255 arrondi
RGemScale1000:
    cmp eax,1000
    jbe .ok
    mov eax,1000
.ok:
    imul eax,255
    add eax,500
    xor edx,edx
    mov ecx,1000
    div ecx
    ret

; RGemRenderLine : rend work+CUROFF (une ligne) a [RL_OUTCUR].
RGemRenderLine:
    mov qword [rbp+RL_X],0
.xloop:
    mov rax,[rbp+RL_X]
    cmp rax,[rbp+RL_W]
    jae .done
    cmp qword [rbp+RL_PLANES],16
    je .p16
    cmp qword [rbp+RL_PLANES],24
    je .p24
    xor r10d,r10d               ; indice
    mov qword [rbp+RL_SAVECTX],0   ; plan
.plane:
    mov rax,[rbp+RL_SAVECTX]
    cmp rax,[rbp+RL_PLANES]
    jae .pixel
    mov rax,[rbp+RL_SAVECTX]
    imul rax,[rbp+RL_ROWBYTES]
    mov rcx,[rbp+RL_X]
    shr rcx,3
    add rax,rcx
    add rax,[rbp+RL_CUROFF]
    add rax,[r15+INF_WORKPTR]
    movzx eax,byte [rax]
    mov rcx,[rbp+RL_X]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov rcx,[rbp+RL_SAVECTX]
    shl eax,cl
    or r10d,eax
    inc qword [rbp+RL_SAVECTX]
    jmp .plane
.pixel:
    lea rdx,[rbp-1536]
    mov eax,r10d
    mov edx,[rdx+rax*4]
    jmp .put
.p16:
    mov rax,[rbp+RL_X]
    lea rax,[rax*2]
    add rax,[rbp+RL_CUROFF]
    add rax,[r15+INF_WORKPTR]
    movzx eax,word [rax]
    xchg al,ah                  ; RGB565 BE
    mov r8d,eax
    shr r8d,11
    and r8d,31
    mov edx,r8d
    shl r8d,3
    shr edx,2
    or r8d,edx                  ; R
    mov r9d,eax
    shr r9d,5
    and r9d,63
    mov edx,r9d
    shl r9d,2
    shr edx,4
    or r9d,edx                  ; G
    mov edx,eax
    and edx,31
    mov eax,edx
    shl edx,3
    shr eax,2
    or edx,eax                  ; B
    mov eax,r8d
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,edx
    or eax,0xFF000000
    mov edx,eax
    jmp .put
.p24:
    mov rax,[rbp+RL_X]
    lea rax,[rax+rax*2]
    add rax,[rbp+RL_CUROFF]
    add rax,[r15+INF_WORKPTR]
    movzx r8d,byte [rax]        ; R
    movzx r9d,byte [rax+1]      ; G
    movzx edx,byte [rax+2]      ; B
    mov eax,r8d
    shl eax,16
    shl r9d,8
    or eax,r9d
    or eax,edx
    or eax,0xFF000000
    mov edx,eax
.put:
    mov rax,[rbp+RL_OUTCUR]
    mov [rax],edx
    add qword [rbp+RL_OUTCUR],4
    inc qword [rbp+RL_X]
    jmp .xloop
.done:
    ret

; ---------------------------------------------------------------- tables
section .data
; Palette VIC-II (Pepto), BGRA : noir blanc rouge cyan violet vert
; bleu jaune orange brun rouge clair gris fonce gris vert clair
; bleu clair gris clair.
RetroC64Pal:
    dd 0xFF000000,0xFFFFFFFF,0xFF68372B,0xFF70A4B2
    dd 0xFF6F3D86,0xFF588D43,0xFF352879,0xFFB8C76F
    dd 0xFF6F4F25,0xFF433900,0xFF9A6759,0xFF444444
    dd 0xFF6C6C6C,0xFF9AD284,0xFF6C5EB5,0xFF959595
RetroExtTab:
    db "ic1",0,73,"ic2",0,74,"ic3",0,75
    db "ce1",0,70,"tg1",0,72,"coke",0,72
    db "tn4",0,57
    db "tn5",0,58
    db "tn6",0,59
    db "pac",0,53
    db "lpk",0,54
    db "mpk",0,55
    db "hpk",0,56
    db "tny",0,49
    db "tn1",0,50
    db "tn2",0,51
    db "tn3",0,52
    db "doo",0,42
    db "sd0",0,43
    db "sd1",0,44
    db "sd2",0,45
    db "ca1",0,46
    db "ca2",0,47
    db "ca3",0,48
    db "pi1",0,1
    db "pi2",0,2
    db "pi3",0,3
    db "pc1",0,4
    db "pc2",0,5
    db "pc3",0,6
    db "neo",0,7
    db "spc",0,8
    db "sps",0,9
    db "spu",0,10
    db "koa",0,11
    db "kla",0,11
    db "dd",0,12
    db "ddl",0,12
    db "aas",0,40
    db "art",0,13
    db "ocp",0,14
    db "fli",0,15
    db "flc",0,16
    db "macp",0,35
    db "mpnt",0,35
    db "mac",0,35
    db "pntg",0,35
    db "img",0,36
    db "ximg",0,36
    db 0
section .text

%include "atari73_raw.inc"

%include "atari76_packed.inc"

%include "atari77_extra.inc"
%include "atari82_imagic.inc"
