; ============================================================================
; retro_misc.inc - decodeurs retro MSX / Amstrad CPC / Apple II /
; PC-98 MAG / NES CHR / Game Boy / Atari Falcon XGA / ZX Spectrum,
; 100% assembleur maison, Haswell x86-64, aucune librairie de
; decodage, aucun appel Windows : fonctions pures memoire -> BGRA
; pleine resolution, meme ABI que formats1.inc (rcx=buf, rdx=len,
; r8d=thumbSize ignore, r9=info ; retour 1 ok, 0 echec, 2 outCap
; insuffisant (srcW/H poses), 3 workCap insuffisant (workNeeded
; pose)). Inclure APRES decoders.inc (INF_*, BudgetInit/
; BudgetCharge). Ne depend d'aucun autre .inc. Registres preserves :
; rbx, rbp, rdi, rsi, r12-r15 (jamais touches hors rbp cadre).
; Bornes strictes : toute lecture bornee par len (<= 2 Gio-1),
; dimensions <= 64 Mpx, donnees tronquees = echec (jamais d'image
; partielle rendue comme ok), reliquat apres l'image ignore sauf
; mention contraire. Budget dur : BudgetCharge(4096 + len/8 +
; pixels/8) une fois les dimensions connues (+ flux MAG) ;
; depassement = retour 0 detail 33. Alpha toujours 255.
; INF_SCALE=1, INF_OUTW/H = INF_SRCW/H.
;
; Detail (info+64) = 75 | contexte<<8. Octet bas remplace par 16
; (outCap), 17 (workCap), 33 (budget) en conservant le contexte,
; comme formats1.inc (50) et retro_atari_c64.inc (74).
; Contextes / entrees par format (signature/taille verifiees,
; retour 0 si le fichier n'est pas de ce format, jamais 4) :
;   1  DecodeRetroMsxSc2Native    MSX SCREEN 2   INF_FMT '2'
;   2  DecodeRetroMsxSc5Native    MSX SCREEN 5   INF_FMT '5'
;   3  DecodeRetroMsxSc7Native    MSX SCREEN 7   INF_FMT '7'
;   4  DecodeRetroMsxSc8Native    MSX SCREEN 8   INF_FMT '8'
;   5  DecodeRetroMsxGe5Native    MSX GE5        INF_FMT 'G'
;   6  DecodeRetroCpcNative       Amstrad CPC    INF_FMT 'C'
;   7  DecodeRetroAppleHgrNative  Apple II HGR   INF_FMT 'H'
;   8  DecodeRetroAppleShrNative  Apple IIgs SHR INF_FMT 'A'
;   9  DecodeRetroMagNative       PC-98 MAG      INF_FMT 'M'
;   10 DecodeRetroNesChrNative    NES CHR        INF_FMT 'N'
;   11 DecodeRetroGbTilesNative   Game Boy tuiles INF_FMT 'B'
;   12 DecodeRetroFalconXgaNative Atari Falcon XGA INF_FMT 'X'
;   13 DecodeRetroZxScreenNative  ZX Spectrum ecran 6912 o, CONTENU
;      seulement : aucune extension n'est associee ici, et surtout
;      pas l'extension ecran de veille Windows retiree de la table
;      des formats (revue secu, jamais executable au double-clic).
;      L'appelant ne doit router vers cette entree que sur un
;      contenu de 6912 octets deja reconnu par une voie sure.
; Work (INF_WORKNEED) : 0 partout sauf MAG (octets d'indices
; decompresses + tampon d'actions, voir plus bas).
;
; FORMATS ET CHOIX DOCUMENTES :
; MSX commun : en-tete BSAVE optionnel (FE, debut LE16 = 0, fin
; LE16 inclusive, exec LE16 ignore ; fichier plus court que la fin
; declaree = echec, reliquat ignore) ou dump VRAM brut depuis 0.
; Echelle 3 bits arrondie v*255/7 (table). Couleur 0 transparente
; rendue noire opaque (fond/bordure inconnus dans le fichier).
; SC2 256x192 : dump >= 0x3800 o ; motifs 0x0000, noms 0x1800,
; couleurs 0x2000, 3 banques de 256 tuiles 8x8, bit MSB a gauche,
; quartet haut = encre, bas = fond ; palette TMS9918 figee
; (valeurs MAME ci-dessous), palette MSX2 a 0x1B80 ignoree.
; SC5/GE5 256xH (H = min(212, octets/128), >= 1) : 4 bpp quartet
; haut a gauche ; palette 16 couleurs RGB333 (2 o/couleur :
; 0RRR0BBB puis 00000GGG) lue a l'adresse VRAM 0x7680 si le dump
; l'atteint, sinon palette MSX2 par defaut. GE5 = synonyme SC5
; (palette normalement presente), meme decodeur, contexte propre.
; SC7 512xH (H = min(212, octets/256)) : 4 bpp quartet haut a
; gauche ; palette a 0xFA80 si presente, sinon defaut MSX2.
; SC8 256xH (H = min(212, octets/256)) : octet GGGRRRBB direct,
; niveaux bleus V9938 0,2,4,7 puis echelle 3 bits.
; Amstrad CPC : ecran 16 Kio entrelace (ligne y a
; (y&7)*0x800 + (y>>3)*80, 80 o/ligne), avec ou sans en-tete
; AMSDOS 128 o (somme de controle 0..66 = mot LE a +67 exige).
; Sans autre information : mode 0 (160x200), stylo i = couleur
; firmware i (repli documente, la palette reelle n'est pas dans
; un dump nu). Trailer optionnel de 18 o apres l'ecran (convention
; de ce decodeur, fichier 16402 ou 16530 o) : mode 0/1/2, 16
; encres firmware 0..26, bordure ignoree ; modes 0=160x200 16
; stylos, 1=320x200 4 stylos, 2=640x200 2 stylos, encodage des
; bits entrelaces du Gate Array ; 27 couleurs firmware niveaux
; 0/128/255. Toute autre taille = echec.
; Apple II HGR 280x192 : dump 8184..8192 o, ligne y a
; (y&7)*0x400 + ((y>>3)&7)*0x80 + (y>>6)*40, 40 o, 7 pixels par
; octet bit 0 a gauche, bit 7 = groupe de couleurs. Modele
; artefact NTSC documente : bit 0 = noir ; bit 1 avec voisin
; gauche ou droit a 1 = blanc ; sinon couleur selon parite de x
; et bit 7 (x pair : violet/bleu, x impair : vert/orange).
; Apple IIgs SHR : dump 32768 o (pixels 32000, SCB 200 a 0x7D00,
; palettes 16x16 RGB444 LE $0RGB a 0x7E00, echelle v*17) ou
; 38400 o "3200 couleurs" (pixels + 200 palettes de ligne).
; SCB : bit 7 = ligne 640, bit 5 = remplissage (indice 0 =
; couleur precedente de la ligne, 320 seulement), bits 0..3 =
; palette. Sortie 640 de large si une ligne est en 640 (lignes
; 320 doublees), sinon 320 ; indice 640 = position*4 + valeur.
; PC-98 MAG (MAKI02 seulement, MAKI01 refuse) : signature
; "MAKI02  ", commentaire termine par 1A puis premier 00 = debut
; d'en-tete (recherche bornee a 4096 o), champs LE (modele,
; drapeaux, mode ecran, bords inclusifs, offsets flag A / flag B /
; flux pixels depuis l'en-tete, tailles declarees ignorees),
; palette GRB entre en-tete+32 et flag A (<= 256 triplets,
; manquants = noir). 16 couleurs (4 bpp, quartet haut a gauche)
; ou 256 couleurs (mode bit 7, 8 bpp). Decompression par mots de
; 16 bits : bits flag A MSB d'abord, octet flag B XOR dans le
; tampon d'actions (largeur_octets/4, cyclique), quartets haut
; puis bas, 0 = mot du flux pixels, 1..15 = copie d'un mot deja
; decode (table des deplacements ci-dessous, source avant le
; debut = mot nul). Bords gauche/droit paddes au multiple de
; 4 octets puis rognes. Mode bit 0 (16 couleurs) = pixels deux
; fois plus hauts, sortie doublee en hauteur. Echelle palette :
; 4 bits hauts repliques par defaut, 3 bits modele MSX (03),
; 5 bits X68000 (68), 8 bits Mac (99) et 256 couleurs non-MSX.
; Modes YJK MSX2+ (modele 03, drapeaux 24/34/44) refuses
; proprement plutot que rendus faux. Bornes : largeur/hauteur
; <= 8192, largeur_octets <= 16384. Work = largeur_octets *
; hauteur_source + largeur_octets/4.
; NES CHR : tuiles 8x8 de 16 o (plan bas 8 o puis plan haut 8 o,
; MSB a gauche, indice = haut*2+bas), planche 16 tuiles de large
; (moins si moins de tuiles), derniere rangee completee en
; indice 0 ; palette grise documentee 0/85/170/255 (aucune
; palette dans le fichier). 1..16384 tuiles, taille multiple 16.
; Game Boy tuiles (.gbt brut) : tuiles 8x8 de 16 o entrelacees
; par ligne (octet bas puis haut, MSB a gauche), meme planche ;
; palette DMG verte figee, indice 0 le plus clair. Le conteneur
; projet GBTD n'est pas revendique : seuls les dumps bruts de
; tuiles 2bpp (multiple de 16) sont acceptes.
; Atari Falcon XGA : RGB565 BE sans en-tete, taille exacte
; 153600 o = 320x240 ou 368640 o = 384x480, echelles 5/6/5 bits
; par replication ; toute autre taille = echec.
; ZX Spectrum : exactement 6912 o, bitmap 6144 o entrelace
; ((y&C0)<<5)|((y&7)<<8)|((y&38)<<2)|colonne, MSB a gauche,
; attributs 768 o (flash ignore phase 0, bright, paper, ink),
; niveaux 205/255, noir inchange par bright. 256x192.
; ============================================================================

%define RM_BUF     -8
%define RM_LEN     -16
%define RM_INFO    -24
%define RM_W       -32
%define RM_H       -40
%define RM_DATAOFF -48
%define RM_CTX     -56
%define RM_FMT     -64
%define RM_WORKNEED -72
%define RM_X       -80
%define RM_Y       -88
%define RM_I       -96
%define RM_J       -104
%define RM_TMP     -112
%define RM_TMP2    -120
%define RM_STRIDE  -128
%define RM_AUXA    -136
%define RM_AUXB    -144
%define RM_AUXC    -152
%define RM_AUXD    -160
%define RM_POS     -168
%define RM_END     -176
%define RM_PALOFF  -184
%define RM_MODE    -192
%define RM_COUNT   -200
%define RM_OUTCUR  -208
%define RM_EXTENT  -224
%define RM_LEFT    -232
%define RM_TOP     -240
%define RM_P1      -248
%define RM_P2      -256
%define RM_P3      -264
%define RM_P4      -272
%define RM_P5      -280
%define RM_P6      -288
%define RM_P7      -296
%define RM_P8      -304
; palette BGRA 256 entrees : [rbp-1536 .. rbp-513]
%define RM_PALBASE 1536

; ---------------------------------------------------------------- entrees
; RM_ENTRY nom, contexte, lettre INF_FMT ; le corps suit la macro.
%macro RM_ENTRY 3
%1:
    push rbp
    mov rbp,rsp
    sub rsp,2048
    mov [rbp+RM_BUF],rcx
    mov [rbp+RM_LEN],rdx
    mov [rbp+RM_INFO],r9
    mov qword [rbp+RM_CTX],%2
    mov qword [rbp+RM_FMT],%3
    call RMInit
    test eax,eax
    jz RMFail
%endmacro

RM_ENTRY DecodeRetroMsxSc2Native,1,'2'
    jmp RMSc2Body
RM_ENTRY DecodeRetroMsxSc5Native,2,'5'
    mov qword [rbp+RM_W],256
    mov qword [rbp+RM_STRIDE],128
    mov qword [rbp+RM_AUXB],0x7680
    jmp RMMsxNibbleBody
; MSX2 SCREEN 6: standalone BSAVE or exact bare VRAM, 512x192/212, packed 2 bpp.
RM_ENTRY DecodeRetroMsxSc6Native,40,'6'
    mov rcx,[rbp+RM_BUF]
    mov rax,[rbp+RM_LEN]
    mov qword [rbp+RM_DATAOFF],0
    cmp rax,24576
    je .extent
    cmp rax,27136
    je .extent
    cmp rax,0x76a0
    je .extent
    cmp rax,32768
    je .extent
    cmp qword [rbp+RM_LEN],7
    jb RMFail
    cmp byte [rcx],0xfe
    jne RMFail
    cmp word [rcx+1],0
    jne RMFail
    cmp word [rcx+5],0
    jne RMFail
    movzx eax,word [rcx+3]
    inc eax
    lea rdx,[rax+7]
    cmp rdx,[rbp+RM_LEN]
    jne RMFail
    mov qword [rbp+RM_DATAOFF],7
.extent:
    mov qword [rbp+RM_H],192
    cmp eax,24576
    je .setup
    mov qword [rbp+RM_H],212
    cmp eax,27136
    je .setup
    cmp eax,0x76a0
    je .setup
    cmp eax,32768
    jne RMFail
.setup:
    mov [rbp+RM_EXTENT],rax
    mov qword [rbp+RM_W],512
    call RMCheck
    cmp eax,1
    jne RMExit
    cmp qword [rbp+RM_EXTENT],0x76a0
    jb .default
    mov eax,0x7680
    call RMMsxPalAt
    jmp .begin
.default:
    call RMMsxDefaultPal
.begin:
    mov r9,[rbp+RM_BUF]
    add r9,[rbp+RM_DATAOFF]
    mov r11,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_H]
    shl r10,7
    lea r8,[rbp-RM_PALBASE]
.byte:
    movzx eax,byte [r9]
    inc r9
%rep 4
    mov edx,eax
    shr edx,6
    and edx,3
    mov ecx,[r8+rdx*4]
    mov [r11],ecx
    add r11,4
    shl eax,2
%endrep
    dec r10
    jnz .byte
    jmp RMOk
; KaGuYa AP: tightly packed straight BGRA rows, bottom to top even with BPP=24.
RM_ENTRY DecodeKaguyaAp83,41,'A'
    cmp qword [rbp+RM_LEN],12
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    cmp word [rcx],'AP'
    jne RMFail
    movzx eax,word [rcx+10]
    cmp eax,24
    je .dims
    cmp eax,32
    jne RMFail
.dims:
    mov eax,[rcx+2]
    mov edx,[rcx+6]
    cmp eax,16384
    ja RMFail
    cmp edx,16384
    ja RMFail
    mov [rbp+RM_W],rax
    mov [rbp+RM_H],rdx
    imul rax,rdx
    lea rax,[rax*4+12]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r8,[rbp+RM_BUF]
    add r8,12
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_W]
    shl r10,2
    mov r11,[rbp+RM_H]
    mov rax,r11
    imul rax,r10
    add r9,rax
.row:
    sub r9,r10
    xor eax,eax
.pixel:
    mov edx,[r8+rax]
    mov [r9+rax],edx
    add rax,4
    cmp rax,r10
    jb .pixel
    add r8,r10
    dec r11
    jnz .row
    jmp RMOk
RM_ENTRY DecodeRetroMsxSc7Native,3,'7'
    mov qword [rbp+RM_W],512
    mov qword [rbp+RM_STRIDE],256
    mov qword [rbp+RM_AUXB],0xFA80
    jmp RMMsxNibbleBody
RM_ENTRY DecodeRetroMsxSc8Native,4,'8'
    jmp RMSc8Body
RM_ENTRY DecodeRetroMsxGe5Native,5,'G'
    mov qword [rbp+RM_W],256
    mov qword [rbp+RM_STRIDE],128
    mov qword [rbp+RM_AUXB],0x7680
    jmp RMMsxNibbleBody
RM_ENTRY DecodeRetroCpcNative,6,'C'
    jmp RMCpcBody
RM_ENTRY DecodeRetroAppleHgrNative,7,'H'
    jmp RMHgrBody
RM_ENTRY DecodeRetroAppleShrNative,8,'A'
    jmp RMShrBody
%include "apple_apf.inc"

RM_ENTRY DecodeAppleDhr77,14,'H'
    cmp qword [rbp+RM_LEN],16384
    jne RMFail
    mov qword [rbp+RM_W],560
    mov qword [rbp+RM_H],384
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r9,[rbp+RM_OUTCUR]
    xor r8d,r8d
.row:
    mov eax,r8d
    and eax,7
    shl eax,10
    mov ecx,r8d
    shr ecx,3
    and ecx,7
    shl ecx,7
    add eax,ecx
    mov ecx,r8d
    shr ecx,6
    imul ecx,40
    add eax,ecx
    add rax,[rbp+RM_BUF]
    mov r10d,40
.pair:
    movzx ecx,byte [rax]
    and ecx,127
    movzx edx,byte [rax+8192]
    shl edx,7
    or ecx,edx
    mov r11d,14
.bits:
    shr ecx,1
    sbb edx,edx
    or edx,0xff000000
    mov [r9],edx
    mov [r9+2240],edx
    add r9,4
    dec r11d
    jnz .bits
    inc rax
    dec r10d
    jnz .pair
    add r9,2240
    inc r8d
    cmp r8d,192
    jb .row
    jmp RMOk

RM_ENTRY DecodeAppleBrooks77,15,'A'
    cmp qword [rbp+RM_LEN],38400
    jne RMFail
    jmp RMShrBody
%include "retro_pc98_v78.inc"

RM_ENTRY DecodeRetroMagNative,9,'M'
    jmp RMMagBody
RM_ENTRY DecodeRetroNesChrNative,10,'N'
    mov qword [rbp+RM_MODE],0
    jmp RMTilesBody
RM_ENTRY DecodeRetroGbTilesNative,11,'B'
    mov qword [rbp+RM_MODE],1
    jmp RMTilesBody
RM_ENTRY DecodeRetroFalconXgaNative,12,'X'
    jmp RMXgaBody
RM_ENTRY DecodeRetroZxScreenNative,13,'Z'
    jmp RMZxBody

RMFail:
    xor eax,eax
RMExit:
    leave
    ret
RMOk:
    mov eax,1
    jmp RMExit

; ---------------------------------------------------------------- helpers
; Convention : rbp = cadre de l'entree. Helpers : ecrase rax, rcx,
; rdx sauf mention ; jamais rbx/rdi/rsi/r8-r15 sauf mention.

; RMInit : info/budget/champs, buf/len valides -> eax 1/0
RMInit:
    mov qword [rbp+RM_WORKNEED],0
    mov qword [rbp+RM_DATAOFF],0
    mov qword [rbp+RM_PALOFF],-1
    mov qword [rbp+RM_MODE],0
    mov qword [rbp+RM_COUNT],0
    mov qword [rbp+RM_W],0
    mov qword [rbp+RM_H],0
    cmp qword [rbp+RM_INFO],0
    je .bad
    mov rcx,[rbp+RM_INFO]
    call BudgetInit
    mov rax,[rbp+RM_INFO]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov rcx,[rbp+RM_FMT]
    mov [rax+INF_FMT],ecx
    mov qword [rax+INF_WORKNEED],0
    mov rcx,[rbp+RM_CTX]
    shl rcx,8
    or rcx,75
    mov [rax+INF_DETAIL],ecx
    cmp qword [rbp+RM_BUF],0
    je .bad
    cmp qword [rbp+RM_LEN],0
    je .bad
    cmp qword [rbp+RM_LEN],2147483647
    ja .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; RMCharge(rdx=unites) -> eax 1/0 (detail 33 si depasse)
RMCharge:
    mov rcx,[rbp+RM_INFO]
    jmp BudgetCharge

; RMCheck : W/H poses par le corps, src/out/scale/fmt/detail/
; workNeeded poses, outCap -> 2, workCap -> 3, budget -> 0,
; sinon 1 et curseur de sortie initialise.
RMCheck:
    mov rcx,[rbp+RM_INFO]
    mov eax,[rbp+RM_W]
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp+RM_H]
    mov [rcx+INF_SRCH],eax
    mov [rcx+INF_OUTH],eax
    mov dword [rcx+INF_SCALE],1
    mov rax,[rbp+RM_FMT]
    mov [rcx+INF_FMT],eax
    mov rax,[rbp+RM_CTX]
    shl rax,8
    or rax,75
    mov [rcx+INF_DETAIL],eax
    mov rax,[rbp+RM_WORKNEED]
    mov [rcx+INF_WORKNEED],rax
    cmp qword [rbp+RM_W],0
    je .fail
    cmp qword [rbp+RM_H],0
    je .fail
    cmp qword [rbp+RM_W],67108864
    ja .fail
    cmp qword [rbp+RM_H],67108864
    ja .fail
    mov rax,[rbp+RM_W]
    imul rax,[rbp+RM_H]
    cmp rax,67108864
    ja .fail
    shl rax,2
    mov rcx,[rbp+RM_INFO]
    cmp qword [rcx+INF_OUTPTR],0
    je .fail
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    mov rax,[rbp+RM_WORKNEED]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    test rax,rax
    jz .workok
    cmp qword [rcx+INF_WORKPTR],0
    je .fail
.workok:
    mov rax,[rcx+INF_OUTPTR]
    mov [rbp+RM_OUTCUR],rax
    mov rdx,[rbp+RM_W]
    imul rdx,[rbp+RM_H]
    shr rdx,3
    mov rax,[rbp+RM_LEN]
    shr rax,3
    add rdx,rax
    add rdx,4096
    call RMCharge
    test eax,eax
    jz .fail
    mov eax,1
    ret
.outsmall:
    mov rcx,[rbp+RM_INFO]
    mov byte [rcx+INF_DETAIL],16
    mov eax,2
    ret
.worksmall:
    mov rcx,[rbp+RM_INFO]
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    ret
.fail:
    xor eax,eax
    ret

; RMStoreSeq(edx=BGRA) : pixel suivant, curseur avance
RMStoreSeq:
    mov rax,[rbp+RM_OUTCUR]
    mov [rax],edx
    add qword [rbp+RM_OUTCUR],4
    ret

; RMStorePalSeq(rcx=indice palette)
RMStorePalSeq:
    lea rax,[rbp-RM_PALBASE]
    mov edx,[rax+rcx*4]
    jmp RMStoreSeq

; RMStoreXY(edx=BGRA) : pixel (RM_X, RM_Y)
RMStoreXY:
    mov rax,[rbp+RM_Y]
    imul rax,[rbp+RM_W]
    add rax,[rbp+RM_X]
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_OUTPTR]
    mov [rcx+rax*4],edx
    ret

; RMStorePalXY(rcx=indice palette)
RMStorePalXY:
    lea rax,[rbp-RM_PALBASE]
    mov edx,[rax+rcx*4]
    jmp RMStoreXY

; RMPalCopy(rcx=table BGRA, rdx=nombre) : palette[0..n) = table
RMPalCopy:
    mov [rbp+RM_TMP],rcx
    mov [rbp+RM_TMP2],rdx
    mov qword [rbp+RM_I],0
.loop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_TMP2]
    jae .done
    mov rcx,[rbp+RM_TMP]
    mov edx,[rcx+rax*4]
    lea rcx,[rbp-RM_PALBASE]
    mov [rcx+rax*4],edx
    inc qword [rbp+RM_I]
    jmp .loop
.done:
    ret

; RMPalZero256 : palette entiere noire opaque
RMPalZero256:
    lea rcx,[rbp-RM_PALBASE]
    xor eax,eax
.loop:
    mov dword [rcx+rax*4],0xFF000000
    inc rax
    cmp rax,256
    jb .loop
    ret

; RMMsxDefaultPal : palette MSX2 par defaut (16, RGB333)
RMMsxDefaultPal:
    mov qword [rbp+RM_I],0
.loop:
    cmp qword [rbp+RM_I],16
    jae .done
    mov rax,[rbp+RM_I]
    lea rax,[rax+rax*2]           ; *3
    lea rcx,[RMMsxDefRgb]
    movzx edx,byte [rcx+rax]      ; R 0..7
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    shl edx,16
    mov [rbp+RM_TMP],rdx
    mov rax,[rbp+RM_I]
    lea rax,[rax+rax*2]
    lea rcx,[RMMsxDefRgb]
    movzx edx,byte [rcx+rax+1]    ; G
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    shl edx,8
    or [rbp+RM_TMP],rdx
    mov rax,[rbp+RM_I]
    lea rax,[rax+rax*2]
    lea rcx,[RMMsxDefRgb]
    movzx edx,byte [rcx+rax+2]    ; B
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    or rdx,[rbp+RM_TMP]
    or edx,0xFF000000
    mov rax,[rbp+RM_I]
    lea rcx,[rbp-RM_PALBASE]
    mov [rcx+rax*4],edx
    inc qword [rbp+RM_I]
    jmp .loop
.done:
    ret

; RMMsxPalAt(rax=offset VRAM palette) : 16 couleurs depuis le dump
; (dataOff + rax), format 0RRR0BBB / 00000GGG par couleur.
RMMsxPalAt:
    add rax,[rbp+RM_DATAOFF]
    mov [rbp+RM_PALOFF],rax
    mov qword [rbp+RM_I],0
.loop:
    cmp qword [rbp+RM_I],16
    jae .done
    mov rax,[rbp+RM_I]
    shl rax,1
    add rax,[rbp+RM_PALOFF]
    mov rcx,[rbp+RM_BUF]
    movzx edx,byte [rcx+rax]      ; 0RRR0BBB
    mov [rbp+RM_TMP],rdx
    shr edx,4
    and edx,7                     ; R
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    shl edx,16
    mov [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_I]
    shl rax,1
    add rax,[rbp+RM_PALOFF]
    mov rcx,[rbp+RM_BUF]
    movzx edx,byte [rcx+rax+1]    ; 00000GGG
    and edx,7
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    shl edx,8
    or [rbp+RM_TMP2],rdx
    mov rdx,[rbp+RM_TMP]
    and edx,7                     ; B
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rdx]
    or rdx,[rbp+RM_TMP2]
    or edx,0xFF000000
    mov rax,[rbp+RM_I]
    lea rcx,[rbp-RM_PALBASE]
    mov [rcx+rax*4],edx
    inc qword [rbp+RM_I]
    jmp .loop
.done:
    ret

; RMMsxExtent -> eax 1/0 ; pose RM_DATAOFF et RM_EXTENT (octets
; VRAM disponibles depuis l'adresse 0). BSAVE si FE + debut 0.
RMMsxExtent:
    mov qword [rbp+RM_DATAOFF],0
    mov rax,[rbp+RM_LEN]
    mov [rbp+RM_EXTENT],rax
    cmp qword [rbp+RM_LEN],7
    jb .raw
    mov rcx,[rbp+RM_BUF]
    cmp byte [rcx],0xFE
    jne .raw
    cmp word [rcx+1],0
    jne .raw
    movzx eax,word [rcx+3]        ; fin inclusive
    inc rax                       ; extent declare
    mov rdx,[rbp+RM_LEN]
    sub rdx,7
    cmp rax,rdx
    ja .bad                       ; tronque par rapport a l'en-tete
    mov qword [rbp+RM_DATAOFF],7
    mov [rbp+RM_EXTENT],rax
.raw:
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; ---------------------------------------------------------------- MSX SC2
RMSc2Body:
    call RMMsxExtent
    test eax,eax
    jz RMFail
    cmp qword [rbp+RM_EXTENT],0x3800
    jb RMFail
    mov qword [rbp+RM_W],256
    mov qword [rbp+RM_H],192
    call RMCheck
    cmp eax,1
    jne RMExit
    lea rcx,[RMTmsPal]
    mov edx,16
    call RMPalCopy
    mov qword [rbp+RM_Y],0
.yloop:
    cmp qword [rbp+RM_Y],192
    jae RMOk
    mov qword [rbp+RM_X],0        ; colonne de tuile 0..31
.xloop:
    cmp qword [rbp+RM_X],32
    jae .ynext
    ; nom = data[0x1800 + (y>>3)*32 + tx]
    mov rax,[rbp+RM_Y]
    shr rax,3
    shl rax,5
    add rax,[rbp+RM_X]
    add rax,0x1800
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    ; motif = banque*256 + nom ; banque = y>>6
    mov rcx,[rbp+RM_Y]
    shr rcx,6
    shl rcx,8
    add rax,rcx
    shl rax,3                     ; *8 lignes
    mov rcx,[rbp+RM_Y]
    and rcx,7
    add rax,rcx
    mov [rbp+RM_TMP],rax          ; offset motif
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXA],rax         ; bits motif
    mov rax,[rbp+RM_TMP]
    add rax,0x2000
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXB],rax         ; couleur encre/fond
    mov qword [rbp+RM_J],0        ; bit 0..7, MSB d'abord
.bitloop:
    cmp qword [rbp+RM_J],8
    jae .xnext
    mov rcx,7
    sub rcx,[rbp+RM_J]
    mov rax,[rbp+RM_AUXA]
    shr rax,cl
    and eax,1
    test eax,eax
    jz .bg
    mov rcx,[rbp+RM_AUXB]
    shr rcx,4
    and rcx,15
    jmp .store
.bg:
    mov rcx,[rbp+RM_AUXB]
    and rcx,15
.store:
    call RMStorePalSeq
    inc qword [rbp+RM_J]
    jmp .bitloop
.xnext:
    inc qword [rbp+RM_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RM_Y]
    jmp .yloop

; ------------------------------------------------- MSX SC5/SC7/GE5 (4 bpp)
; RM_W, RM_STRIDE, RM_AUXB = adresse VRAM palette poses par l'entree.
RMMsxNibbleBody:
    call RMMsxExtent
    test eax,eax
    jz RMFail
    mov rax,[rbp+RM_EXTENT]
    xor edx,edx
    div qword [rbp+RM_STRIDE]
    test rax,rax
    jz RMFail
    cmp rax,212
    jbe .h
    mov rax,212
.h:
    mov [rbp+RM_H],rax
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_AUXB]
    add rax,32
    cmp rax,[rbp+RM_EXTENT]
    ja .defpal
    mov rax,[rbp+RM_AUXB]
    call RMMsxPalAt
    jmp .pixels
.defpal:
    call RMMsxDefaultPal
.pixels:
    mov rax,[rbp+RM_STRIDE]
    imul rax,[rbp+RM_H]
    mov [rbp+RM_COUNT],rax        ; octets pixels
    mov qword [rbp+RM_I],0
.loop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_COUNT]
    jae RMOk
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_TMP],rax
    shr rax,4
    mov rcx,rax
    call RMStorePalSeq
    mov rcx,[rbp+RM_TMP]
    and rcx,15
    call RMStorePalSeq
    inc qword [rbp+RM_I]
    jmp .loop

; ---------------------------------------------------------------- MSX SC8
RMSc8Body:
    call RMMsxExtent
    test eax,eax
    jz RMFail
    mov rax,[rbp+RM_EXTENT]
    shr rax,8                     ; /256
    test rax,rax
    jz RMFail
    cmp rax,212
    jbe .h
    mov rax,212
.h:
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_W],256
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_H]
    shl rax,8
    mov [rbp+RM_COUNT],rax
    mov qword [rbp+RM_I],0
.loop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_COUNT]
    jae RMOk
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]      ; GGGRRRBB
    mov [rbp+RM_TMP],rax
    shr rax,2
    and rax,7                     ; R
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rax]
    shl edx,16
    mov [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    shr rax,5
    and rax,7                     ; G
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rax]
    shl edx,8
    or [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    and rax,3                     ; B 2 bits -> niveau 0,2,4,7
    lea rcx,[RMSc8Blue]
    movzx eax,byte [rcx+rax]
    lea rcx,[RMScale3]
    movzx edx,byte [rcx+rax]
    or rdx,[rbp+RM_TMP2]
    or edx,0xFF000000
    call RMStoreSeq
    inc qword [rbp+RM_I]
    jmp .loop

; ---------------------------------------------------------------- CPC
; RM_AUXA = offset trailer (-1 aucun), RM_MODE = mode, palette
; construite apres RMCheck.
RMCpcBody:
    mov qword [rbp+RM_DATAOFF],0
    mov qword [rbp+RM_AUXA],-1
    mov rax,[rbp+RM_LEN]
    cmp rax,16384
    je .dims
    cmp rax,16402
    je .trailer
    cmp rax,16512
    je .amsdos
    cmp rax,16530
    je .amsdos
    jmp RMFail
.amsdos:
    ; somme de controle AMSDOS : somme octets 0..66 = mot LE a +67
    mov rcx,[rbp+RM_BUF]
    xor eax,eax
    xor edx,edx
.sum:
    cmp rdx,67
    jae .sumdone
    movzx r8d,byte [rcx+rdx]
    add eax,r8d
    inc rdx
    jmp .sum
.sumdone:
    movzx edx,word [rcx+67]
    cmp eax,edx
    jne RMFail
    mov qword [rbp+RM_DATAOFF],128
    cmp qword [rbp+RM_LEN],16530
    jne .dims
.trailer:
    mov rax,[rbp+RM_DATAOFF]
    add rax,16384
    mov [rbp+RM_AUXA],rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]      ; mode
    cmp rax,2
    ja RMFail
    mov [rbp+RM_MODE],rax
    mov qword [rbp+RM_I],0
.inkcheck:
    cmp qword [rbp+RM_I],17       ; 16 encres + bordure
    jae .dims
    mov rax,[rbp+RM_AUXA]
    add rax,[rbp+RM_I]
    inc rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    cmp rax,26
    ja RMFail
    inc qword [rbp+RM_I]
    jmp .inkcheck
.dims:
    mov qword [rbp+RM_H],200
    mov rax,[rbp+RM_MODE]
    cmp rax,1
    je .w320
    cmp rax,2
    je .w640
    mov qword [rbp+RM_W],160
    jmp .check
.w320:
    mov qword [rbp+RM_W],320
    jmp .check
.w640:
    mov qword [rbp+RM_W],640
.check:
    call RMCheck
    cmp eax,1
    jne RMExit
    ; palette stylos : trailer encres, sinon stylo i = firmware i
    mov qword [rbp+RM_I],0
.pal:
    cmp qword [rbp+RM_I],16
    jae .pixels
    cmp qword [rbp+RM_AUXA],-1
    je .paldef
    mov rax,[rbp+RM_AUXA]
    add rax,[rbp+RM_I]
    inc rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    jmp .palstore
.paldef:
    mov rax,[rbp+RM_I]
.palstore:
    lea rcx,[RMCpcPal]
    mov edx,[rcx+rax*4]
    mov rax,[rbp+RM_I]
    lea rcx,[rbp-RM_PALBASE]
    mov [rcx+rax*4],edx
    inc qword [rbp+RM_I]
    jmp .pal
.pixels:
    mov qword [rbp+RM_Y],0
.yloop:
    cmp qword [rbp+RM_Y],200
    jae RMOk
    mov qword [rbp+RM_X],0        ; octet 0..79
.xloop:
    cmp qword [rbp+RM_X],80
    jae .ynext
    mov rax,[rbp+RM_Y]
    and rax,7
    shl rax,11                    ; *0x800
    mov rcx,[rbp+RM_Y]
    shr rcx,3
    imul rcx,80
    add rax,rcx
    add rax,[rbp+RM_X]
    add rax,[rbp+RM_DATAOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_TMP],rax          ; octet ecran
    cmp qword [rbp+RM_MODE],1
    je .mode1
    cmp qword [rbp+RM_MODE],2
    je .mode2
    ; mode 0 : p0 bits (7,3,5,1) -> pen bits (0,1,2,3)
    ;          p1 bits (6,2,4,0) -> pen bits (0,1,2,3)
    mov rax,[rbp+RM_TMP]
    shr rax,7
    and eax,1
    mov [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    shr rax,3
    and eax,1
    shl eax,1
    or [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    shr rax,5
    and eax,1
    shl eax,2
    or [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    shr rax,1
    and eax,1
    shl eax,3
    or [rbp+RM_AUXB],rax
    mov rcx,[rbp+RM_AUXB]
    call RMStorePalSeq
    mov rax,[rbp+RM_TMP]
    shr rax,6
    and eax,1
    mov [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    shr rax,2
    and eax,1
    shl eax,1
    or [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    shr rax,4
    and eax,1
    shl eax,2
    or [rbp+RM_AUXB],rax
    mov rax,[rbp+RM_TMP]
    and eax,1
    shl eax,3
    or [rbp+RM_AUXB],rax
    mov rcx,[rbp+RM_AUXB]
    call RMStorePalSeq
    jmp .xnext
.mode1:
    mov qword [rbp+RM_J],0
.m1loop:
    cmp qword [rbp+RM_J],4
    jae .xnext
    mov rcx,7
    sub rcx,[rbp+RM_J]
    mov rax,[rbp+RM_TMP]
    shr rax,cl
    and eax,1                     ; bit 0 du stylo
    mov [rbp+RM_AUXB],rax
    mov rcx,3
    sub rcx,[rbp+RM_J]
    mov rax,[rbp+RM_TMP]
    shr rax,cl
    and eax,1                     ; bit 1 du stylo
    shl eax,1
    or [rbp+RM_AUXB],rax
    mov rcx,[rbp+RM_AUXB]
    call RMStorePalSeq
    inc qword [rbp+RM_J]
    jmp .m1loop
.mode2:
    mov qword [rbp+RM_J],0
.m2loop:
    cmp qword [rbp+RM_J],8
    jae .xnext
    mov rcx,7
    sub rcx,[rbp+RM_J]
    mov rax,[rbp+RM_TMP]
    shr rax,cl
    and eax,1
    mov rcx,rax
    call RMStorePalSeq
    inc qword [rbp+RM_J]
    jmp .m2loop
.xnext:
    inc qword [rbp+RM_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RM_Y]
    jmp .yloop

; ---------------------------------------------------------------- Apple HGR
; RMHgrBit(rax=x) -> eax bit (0/1), edx bit 7 de l'octet de x.
; Ligne = RM_Y. Ecrase rax, rcx, rdx.
RMHgrBit:
    mov [rbp+RM_TMP],rax
    xor edx,edx
    mov rcx,7
    div rcx                       ; rax = octet, rdx = bit
    mov [rbp+RM_TMP2],rdx
    mov [rbp+RM_AUXC],rax
    mov rax,[rbp+RM_Y]
    and rax,7
    shl rax,10                    ; *0x400
    mov rcx,[rbp+RM_Y]
    shr rcx,3
    and rcx,7
    shl rcx,7                     ; *0x80
    add rax,rcx
    mov rcx,[rbp+RM_Y]
    shr rcx,6
    imul rcx,40
    add rax,rcx
    add rax,[rbp+RM_AUXC]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXD],rax
    mov rcx,[rbp+RM_TMP2]
    shr rax,cl
    and eax,1
    mov rdx,[rbp+RM_AUXD]
    shr rdx,7
    and edx,1
    ret

RMHgrBody:
    cmp qword [rbp+RM_LEN],8184
    jb RMFail
    cmp qword [rbp+RM_LEN],8192
    ja RMFail
    mov qword [rbp+RM_W],280
    mov qword [rbp+RM_H],192
    call RMCheck
    cmp eax,1
    jne RMExit
    lea rcx,[RMHgrPal]
    mov edx,6
    call RMPalCopy
    mov qword [rbp+RM_Y],0
.yloop:
    cmp qword [rbp+RM_Y],192
    jae RMOk
    mov qword [rbp+RM_X],0
.xloop:
    cmp qword [rbp+RM_X],280
    jae .ynext
    mov rax,[rbp+RM_X]
    call RMHgrBit
    mov [rbp+RM_AUXA],rax         ; bit courant
    mov [rbp+RM_AUXB],rdx         ; groupe couleurs
    test rax,rax
    jz .black
    ; voisin gauche ?
    cmp qword [rbp+RM_X],0
    je .right
    mov rax,[rbp+RM_X]
    dec rax
    call RMHgrBit
    test eax,eax
    jnz .white
.right:
    cmp qword [rbp+RM_X],279
    jae .color
    mov rax,[rbp+RM_X]
    inc rax
    call RMHgrBit
    test eax,eax
    jnz .white
.color:
    mov rax,[rbp+RM_X]
    and eax,1
    test eax,eax
    jnz .odd
    cmp qword [rbp+RM_AUXB],0
    je .purple
    mov ecx,4                     ; bleu
    jmp .store
.purple:
    mov ecx,1
    jmp .store
.odd:
    cmp qword [rbp+RM_AUXB],0
    je .green
    mov ecx,3                     ; orange
    jmp .store
.green:
    mov ecx,2
    jmp .store
.black:
    xor ecx,ecx
    jmp .store
.white:
    mov ecx,5
.store:
    call RMStorePalSeq
    inc qword [rbp+RM_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RM_Y]
    jmp .yloop

; ---------------------------------------------------------------- Apple SHR
; RMShrPal(rax=offset palette 16 couleurs RGB444 LE)
RMShrPal:
    mov [rbp+RM_PALOFF],rax
    mov qword [rbp+RM_I],0
.loop:
    cmp qword [rbp+RM_I],16
    jae .done
    mov rax,[rbp+RM_I]
    shl rax,1
    add rax,[rbp+RM_PALOFF]
    mov rcx,[rbp+RM_BUF]
    movzx eax,word [rcx+rax]      ; $0RGB
    mov [rbp+RM_TMP],rax
    shr rax,8
    and rax,15                    ; R
    mov rdx,rax
    shl rdx,4
    or rdx,rax
    shl rdx,16
    mov [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    shr rax,4
    and rax,15                    ; G
    mov rdx,rax
    shl rdx,4
    or rdx,rax
    shl rdx,8
    or [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    and rax,15                    ; B
    mov rdx,rax
    shl rdx,4
    or rdx,rax
    or rdx,[rbp+RM_TMP2]
    or edx,0xFF000000
    mov rax,[rbp+RM_I]
    lea rcx,[rbp-RM_PALBASE]
    mov [rcx+rax*4],edx
    inc qword [rbp+RM_I]
    jmp .loop
.done:
    ret

RMShrBody:
    cmp qword [rbp+RM_LEN],38400
    je .brooks
    cmp qword [rbp+RM_LEN],32768
    jne RMFail
    mov qword [rbp+RM_MODE],0     ; 0 = dump SCB, 1 = Brooks
    ; largeur 640 si une ligne SCB bit 7
    mov qword [rbp+RM_W],320
    mov qword [rbp+RM_I],0
.scan:
    cmp qword [rbp+RM_I],200
    jae .dims
    mov rax,[rbp+RM_I]
    add rax,0x7D00
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    test eax,0x80
    jz .scannext
    mov qword [rbp+RM_W],640
.scannext:
    inc qword [rbp+RM_I]
    jmp .scan
.brooks:
    mov qword [rbp+RM_MODE],1
    mov qword [rbp+RM_W],320
.dims:
    mov qword [rbp+RM_H],200
    call RMCheck
    cmp eax,1
    jne RMExit
    mov qword [rbp+RM_Y],0
.yloop:
    cmp qword [rbp+RM_Y],200
    jae RMOk
    cmp qword [rbp+RM_MODE],1
    je .brooksline
    mov rax,[rbp+RM_Y]
    add rax,0x7D00
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXA],rax         ; SCB
    and rax,15
    shl rax,5                     ; palette * 32
    add rax,0x7E00
    call RMShrPal
    jmp .line
.brooksline:
    mov qword [rbp+RM_AUXA],0
    mov rax,[rbp+RM_Y]
    shl rax,5
    add rax,32000
    call RMShrPal
.line:
    mov qword [rbp+RM_AUXB],0     ; dernier indice (remplissage)
    mov qword [rbp+RM_X],0        ; octet 0..159
.xloop:
    cmp qword [rbp+RM_X],160
    jae .ynext
    mov rax,[rbp+RM_Y]
    imul rax,160
    add rax,[rbp+RM_X]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_TMP],rax
    test qword [rbp+RM_AUXA],0x80
    jnz .line640
    ; 320 : quartets haut puis bas
    mov qword [rbp+RM_J],0
.qloop:
    cmp qword [rbp+RM_J],2
    jae .xnext
    cmp qword [rbp+RM_J],0
    jne .qlow
    mov rax,[rbp+RM_TMP]
    shr rax,4
    and rax,15
    jmp .qhave
.qlow:
    mov rax,[rbp+RM_TMP]
    and rax,15
.qhave:
    test qword [rbp+RM_AUXA],0x20
    jz .qstore
    test rax,rax
    jnz .qkeep
    mov rax,[rbp+RM_AUXB]         ; remplissage
    jmp .qstore
.qkeep:
    mov [rbp+RM_AUXB],rax
.qstore:
    mov rcx,rax
    cmp qword [rbp+RM_MODE],1
    jne .palready
    xor ecx,15                    ; Brooks stores colour 15 first.
.palready:
    call RMStorePalSeq
    cmp qword [rbp+RM_W],640
    jne .qnext
    mov rcx,[rbp+RM_OUTCUR]       ; double le pixel (ligne 320)
    mov edx,[rcx-4]
    call RMStoreSeq
.qnext:
    inc qword [rbp+RM_J]
    jmp .qloop
.line640:
    mov qword [rbp+RM_J],0        ; position 0..3
.p640:
    cmp qword [rbp+RM_J],4
    jae .xnext
    mov rcx,3
    sub rcx,[rbp+RM_J]
    shl rcx,1                     ; decalage 6,4,2,0
    mov rax,[rbp+RM_TMP]
    shr rax,cl
    and rax,3
    mov rcx,[rbp+RM_J]
    xor ecx,2
    shl rcx,2
    add rcx,rax                   ; palette bases 8,12,0,4
    call RMStorePalSeq
    inc qword [rbp+RM_J]
    jmp .p640
.xnext:
    inc qword [rbp+RM_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RM_Y]
    jmp .yloop

; ---------------------------------------------------------------- PC-98 MAG
; RMLE16(rax=offset) -> rax ; RMLE32 idem. Ecrase rax, rcx.
RMLE16:
    mov rcx,[rbp+RM_BUF]
    movzx eax,word [rcx+rax]
    ret
RMLE32:
    mov rcx,[rbp+RM_BUF]
    mov eax,[rcx+rax]
    ret

; RMMagScale(rax=octet palette) -> rax 0..255 selon RM_P7 bits.
RMMagScale:
    cmp qword [rbp+RM_P7],8
    je .done
    cmp qword [rbp+RM_P7],4
    je .b4
    cmp qword [rbp+RM_P7],3
    je .b3
    ; 5 bits : t = v>>3, (t<<3)|(t>>2)
    shr rax,3
    mov rcx,rax
    shl rax,3
    shr rcx,2
    or rax,rcx
    and rax,255
    ret
.b4:
    mov rcx,rax
    and rax,0xF0
    shr rcx,4
    or rax,rcx
    ret
.b3:
    shr rax,5
    mov rcx,rax
    shl rax,5
    mov rdx,rcx
    shl rdx,2
    or rax,rdx
    shr rcx,1
    or rax,rcx
    and rax,255
.done:
    ret

RMMagBody:
    cmp qword [rbp+RM_LEN],64
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    cmp dword [rcx],0x494B414D    ; "MAKI"
    jne RMFail
    cmp dword [rcx+4],0x20203230  ; "02  "
    jne RMFail
    ; commentaire : 1A puis premier 00, recherche bornee a 4096
    mov rax,[rbp+RM_LEN]
    cmp rax,4096
    jbe .scanlim
    mov rax,4096
.scanlim:
    mov [rbp+RM_END],rax
    mov qword [rbp+RM_I],12
.scan1a:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_END]
    jae RMFail
    mov rcx,[rbp+RM_BUF]
    cmp byte [rcx+rax],0x1A
    je .scan00init
    inc qword [rbp+RM_I]
    jmp .scan1a
.scan00init:
    inc qword [rbp+RM_I]
.scan00:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_END]
    jae RMFail
    mov rcx,[rbp+RM_BUF]
    cmp byte [rcx+rax],0
    je .header
    inc qword [rbp+RM_I]
    jmp .scan00
.header:
    mov rax,[rbp+RM_I]
    mov [rbp+RM_POS],rax          ; debut en-tete
    add rax,32
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov rcx,[rbp+RM_BUF]
    add rcx,[rbp+RM_POS]
    movzx eax,byte [rcx+1]
    mov [rbp+RM_P8],rax           ; modele
    movzx eax,byte [rcx+2]
    mov [rbp+RM_TMP],rax          ; drapeaux modele
    movzx eax,byte [rcx+3]
    mov [rbp+RM_MODE],rax         ; mode ecran
    ; bpp et aspect
    mov qword [rbp+RM_AUXD],1
    cmp qword [rbp+RM_P8],3
    je .msxmode
    test qword [rbp+RM_MODE],0x80
    jnz .bpp8
    mov qword [rbp+RM_AUXB],4
    test qword [rbp+RM_MODE],1
    jz .geom
    mov qword [rbp+RM_AUXD],2
    jmp .geom
.bpp8:
    mov qword [rbp+RM_AUXB],8
    jmp .geom
.msxmode:
    mov rax,[rbp+RM_TMP]
    cmp rax,0x24
    je RMFail                     ; YJK refuse proprement
    cmp rax,0x34
    je RMFail
    cmp rax,0x44
    je RMFail
    cmp rax,0x14
    je .bpp8
    cmp rax,0
    je .msx4
    cmp rax,4
    je .msx4a
    cmp rax,0x54
    je .msx4
    jmp RMFail
.msx4a:
    mov qword [rbp+RM_AUXD],2
.msx4:
    mov qword [rbp+RM_AUXB],4
.geom:
    mov rax,[rbp+RM_POS]
    add rax,4
    call RMLE16
    mov [rbp+RM_LEFT],rax
    mov rax,[rbp+RM_POS]
    add rax,6
    call RMLE16
    mov [rbp+RM_TOP],rax
    mov rax,[rbp+RM_POS]
    add rax,8
    call RMLE16
    mov [rbp+RM_TMP],rax          ; bord droit inclusif
    mov rax,[rbp+RM_POS]
    add rax,10
    call RMLE16
    mov [rbp+RM_TMP2],rax         ; bord bas inclusif
    mov rax,[rbp+RM_TMP]
    cmp rax,[rbp+RM_LEFT]
    jb RMFail
    sub rax,[rbp+RM_LEFT]
    inc rax
    mov [rbp+RM_W],rax
    cmp rax,8192
    ja RMFail
    mov rax,[rbp+RM_TMP2]
    cmp rax,[rbp+RM_TOP]
    jb RMFail
    sub rax,[rbp+RM_TOP]
    inc rax
    mov [rbp+RM_P6],rax           ; hauteur source
    cmp rax,8192
    ja RMFail
    imul rax,[rbp+RM_AUXD]
    mov [rbp+RM_H],rax
    ; largeur octets paddee : ppb = 8/bpp
    mov rcx,2
    cmp qword [rbp+RM_AUXB],8
    jne .ppb
    mov rcx,1
.ppb:
    mov [rbp+RM_COUNT],rcx        ; pixels par octet (temporaire)
    mov rax,[rbp+RM_LEFT]
    xor edx,edx
    div rcx
    and rax,-4
    mov [rbp+RM_AUXC],rax         ; bord gauche padde (octets)
    mov rax,[rbp+RM_TMP]
    xor edx,edx
    div qword [rbp+RM_COUNT]
    add rax,4
    and rax,-4                    ; bord droit padde (octets)
    sub rax,[rbp+RM_AUXC]
    mov [rbp+RM_AUXA],rax         ; largeur octets
    mov [rbp+RM_STRIDE],rax
    cmp rax,4
    jb RMFail
    cmp rax,16384
    ja RMFail
    test rax,3
    jnz RMFail
    mov rax,[rbp+RM_AUXC]
    imul rax,[rbp+RM_COUNT]
    mov rcx,[rbp+RM_LEFT]
    sub rcx,rax
    mov [rbp+RM_AUXC],rcx         ; rognage gauche (pixels)
    ; offsets flux
    mov rax,[rbp+RM_POS]
    add rax,12
    call RMLE32
    mov [rbp+RM_P1],rax           ; offset flag A
    mov rax,[rbp+RM_POS]
    add rax,16
    call RMLE32
    mov [rbp+RM_P2],rax           ; offset flag B
    mov rax,[rbp+RM_POS]
    add rax,24
    call RMLE32
    mov [rbp+RM_P3],rax           ; offset pixels
    cmp qword [rbp+RM_P1],32
    jb RMFail
    mov rax,[rbp+RM_P1]
    cmp rax,[rbp+RM_P2]
    ja RMFail
    mov rax,[rbp+RM_P2]
    cmp rax,[rbp+RM_P3]
    ja RMFail
    mov rax,[rbp+RM_POS]
    add rax,[rbp+RM_P3]
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    ; nombre couleurs palette = min(256, (flagA-32)/3)
    mov rax,[rbp+RM_P1]
    sub rax,32
    xor edx,edx
    mov rcx,3
    div rcx
    cmp rax,256
    jbe .palcount
    mov rax,256
.palcount:
    mov [rbp+RM_COUNT],rax
    ; bits palette
    mov qword [rbp+RM_P7],4
    cmp qword [rbp+RM_P8],3
    je .pal3
    cmp qword [rbp+RM_P8],0x68
    je .pal5
    cmp qword [rbp+RM_P8],0x99
    je .pal8
    cmp qword [rbp+RM_AUXB],8
    jne .workneed
    cmp qword [rbp+RM_P8],0x88
    je .workneed
.pal8:
    mov qword [rbp+RM_P7],8
    jmp .workneed
.pal3:
    mov qword [rbp+RM_P7],3
    jmp .workneed
.pal5:
    mov qword [rbp+RM_P7],5
.workneed:
    mov rax,[rbp+RM_AUXA]
    imul rax,[rbp+RM_P6]
    mov [rbp+RM_END],rax          ; octets indices
    mov rcx,[rbp+RM_AUXA]
    shr rcx,2
    add rax,rcx
    mov [rbp+RM_WORKNEED],rax
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rdx,[rbp+RM_END]
    shr rdx,4
    add rdx,4096
    call RMCharge
    test eax,eax
    jz RMFail
    ; palette GRB
    call RMPalZero256
    mov qword [rbp+RM_I],0
.pal:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_COUNT]
    jae .decompinit
    lea rax,[rax+rax*2]
    add rax,[rbp+RM_POS]
    add rax,32
    mov [rbp+RM_TMP],rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]      ; G
    call RMMagScale
    shl rax,8
    mov [rbp+RM_TMP2],rax
    mov rax,[rbp+RM_TMP]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax+1]    ; R
    call RMMagScale
    shl rax,16
    or [rbp+RM_TMP2],rax
    mov rax,[rbp+RM_TMP]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax+2]    ; B
    call RMMagScale
    or rax,[rbp+RM_TMP2]
    or eax,0xFF000000
    mov rcx,[rbp+RM_I]
    lea rdx,[rbp-RM_PALBASE]
    mov [rdx+rcx*4],eax
    inc qword [rbp+RM_I]
    jmp .pal
.decompinit:
    ; positions absolues flux
    mov rax,[rbp+RM_POS]
    add rax,[rbp+RM_P1]
    mov [rbp+RM_P4],rax           ; flag A courant (debut)
    mov rax,[rbp+RM_POS]
    add rax,[rbp+RM_P2]
    mov [rbp+RM_P5],rax           ; fin flag A = debut flag B
    mov [rbp+RM_P2],rax           ; flag B courant
    mov rax,[rbp+RM_POS]
    add rax,[rbp+RM_P3]
    mov [rbp+RM_P3],rax           ; pixels courant
    mov rax,[rbp+RM_P5]
    ; fin flag B = debut pixels (dans P3), gardee en P1
    mov rax,[rbp+RM_P3]
    mov [rbp+RM_P1],rax
    mov qword [rbp+RM_I],0        ; position sortie indices
    mov qword [rbp+RM_J],0        ; indice action
    mov qword [rbp+RM_X],0x80     ; masque flag A
    ; tampon actions a work + RM_END, zero
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,[rbp+RM_END]
    xor eax,eax
    mov rdx,[rbp+RM_AUXA]
    shr rdx,2
.zeroact:
    cmp rax,rdx
    jae .decloop
    mov byte [rcx+rax],0
    inc rax
    jmp .zeroact
.decloop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_END]
    jae .convert
    ; bit flag A
    mov rax,[rbp+RM_P4]
    cmp rax,[rbp+RM_P5]
    jae RMFail
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    and rax,[rbp+RM_X]
    mov [rbp+RM_TMP],rax
    shr qword [rbp+RM_X],1
    jnz .bitdone
    mov qword [rbp+RM_X],0x80
    inc qword [rbp+RM_P4]
.bitdone:
    cmp qword [rbp+RM_TMP],0
    je .action
    mov rax,[rbp+RM_P2]
    cmp rax,[rbp+RM_P1]
    jae RMFail
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    inc qword [rbp+RM_P2]
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,[rbp+RM_END]
    add rcx,[rbp+RM_J]
    xor [rcx],al
.action:
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,[rbp+RM_END]
    add rcx,[rbp+RM_J]
    movzx eax,byte [rcx]
    mov [rbp+RM_TMP],rax          ; octet action
    inc qword [rbp+RM_J]
    mov rax,[rbp+RM_AUXA]
    shr rax,2
    cmp [rbp+RM_J],rax
    jb .nibbles
    mov qword [rbp+RM_J],0
.nibbles:
    mov qword [rbp+RM_Y],0        ; 0 quartet haut, 1 bas
.nibloop:
    cmp qword [rbp+RM_Y],2
    jae .decloop
    cmp qword [rbp+RM_Y],0
    jne .niblow
    mov rax,[rbp+RM_TMP]
    shr rax,4
    and rax,15
    jmp .nibhave
.niblow:
    mov rax,[rbp+RM_TMP]
    and rax,15
.nibhave:
    test rax,rax
    jnz .copy
    mov rax,[rbp+RM_P3]
    add rax,2
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov rax,[rbp+RM_P3]
    mov rcx,[rbp+RM_BUF]
    movzx eax,word [rcx+rax]
    add qword [rbp+RM_P3],2
    jmp .storeword
.copy:
    dec rax
    shl rax,1
    lea rcx,[RMMagDisp]
    movzx edx,byte [rcx+rax]      ; lignes au-dessus
    movzx eax,byte [rcx+rax+1]    ; octets a gauche
    imul rdx,[rbp+RM_AUXA]
    add rax,rdx                   ; deplacement
    mov rcx,[rbp+RM_I]
    sub rcx,rax
    js .zeroword
    mov rax,[rbp+RM_INFO]
    mov rax,[rax+INF_WORKPTR]
    movzx eax,word [rax+rcx]
    jmp .storeword
.zeroword:
    xor eax,eax
.storeword:
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    add rcx,[rbp+RM_I]
    mov [rcx],ax
    add qword [rbp+RM_I],2
    inc qword [rbp+RM_Y]
    jmp .nibloop
.convert:
    mov qword [rbp+RM_Y],0        ; ligne source
.conv_y:
    mov rax,[rbp+RM_Y]
    cmp rax,[rbp+RM_P6]
    jae RMOk
    mov qword [rbp+RM_P8],0       ; repetition aspect
.conv_rep:
    mov rax,[rbp+RM_P8]
    cmp rax,[rbp+RM_AUXD]
    jae .conv_ynext
    mov qword [rbp+RM_X],0
.conv_x:
    mov rax,[rbp+RM_X]
    cmp rax,[rbp+RM_W]
    jae .conv_repnext
    add rax,[rbp+RM_AUXC]         ; pixel padde
    mov [rbp+RM_TMP],rax
    cmp qword [rbp+RM_AUXB],8
    je .conv8
    shr rax,1
    jmp .convbyte
.conv8:
.convbyte:
    mov rcx,[rbp+RM_Y]
    imul rcx,[rbp+RM_AUXA]
    add rax,rcx
    mov rcx,[rbp+RM_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    movzx eax,byte [rcx+rax]
    cmp qword [rbp+RM_AUXB],8
    je .convidx
    test qword [rbp+RM_TMP],1
    jnz .convlow
    shr rax,4
.convlow:
    and rax,15
.convidx:
    mov rcx,rax
    call RMStorePalSeq
    inc qword [rbp+RM_X]
    jmp .conv_x
.conv_repnext:
    inc qword [rbp+RM_P8]
    jmp .conv_rep
.conv_ynext:
    inc qword [rbp+RM_Y]
    jmp .conv_y

; ------------------------------------------------------- NES CHR / Game Boy
; RM_MODE 0 = NES (plans separes), 1 = Game Boy (entrelace).
RMTilesBody:
    mov rax,[rbp+RM_LEN]
    test rax,15
    jnz RMFail
    shr rax,4
    test rax,rax
    jz RMFail
    cmp rax,16384
    ja RMFail
    mov [rbp+RM_COUNT],rax        ; tuiles
    cmp rax,16
    jae .cols16
    shl rax,3
    mov [rbp+RM_W],rax
    mov qword [rbp+RM_H],8
    jmp .check
.cols16:
    mov qword [rbp+RM_W],128
    mov rax,[rbp+RM_COUNT]
    add rax,15
    shr rax,4
    shl rax,3
    mov [rbp+RM_H],rax
.check:
    call RMCheck
    cmp eax,1
    jne RMExit
    cmp qword [rbp+RM_MODE],1
    je .gbpal
    lea rcx,[RMNesPal]
    jmp .pal
.gbpal:
    lea rcx,[RMGbPal]
.pal:
    mov edx,4
    call RMPalCopy
    ; fond indice 0 (derniere rangee incomplete)
    mov rax,[rbp+RM_W]
    imul rax,[rbp+RM_H]
    mov [rbp+RM_TMP],rax
    mov qword [rbp+RM_I],0
.fill:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_TMP]
    jae .tiles
    xor ecx,ecx
    call RMStorePalSeq
    inc qword [rbp+RM_I]
    jmp .fill
.tiles:
    mov qword [rbp+RM_I],0        ; tuile
.tileloop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_COUNT]
    jae RMOk
    mov qword [rbp+RM_J],0        ; ligne tuile
.rowloop:
    cmp qword [rbp+RM_J],8
    jae .tilenext
    mov qword [rbp+RM_X],0        ; colonne dans tuile (temporaire)
.colloop:
    cmp qword [rbp+RM_X],8
    jae .rownext
    ; octets plans
    mov rax,[rbp+RM_I]
    shl rax,4
    cmp qword [rbp+RM_MODE],1
    je .gbbytes
    add rax,[rbp+RM_J]
    mov [rbp+RM_TMP],rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXA],rax         ; plan bas
    mov rax,[rbp+RM_TMP]
    add rax,8
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXB],rax         ; plan haut
    jmp .index
.gbbytes:
    mov rcx,[rbp+RM_J]
    shl rcx,1
    add rax,rcx
    mov [rbp+RM_TMP],rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXA],rax
    mov rax,[rbp+RM_TMP]
    inc rax
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXB],rax
.index:
    mov rcx,7
    sub rcx,[rbp+RM_X]
    mov rax,[rbp+RM_AUXA]
    shr rax,cl
    and eax,1
    mov [rbp+RM_TMP],rax
    mov rcx,7
    sub rcx,[rbp+RM_X]
    mov rax,[rbp+RM_AUXB]
    shr rax,cl
    and eax,1
    shl eax,1
    or rax,[rbp+RM_TMP]
    mov [rbp+RM_TMP2],rax         ; indice
    ; x = (tuile%16)*8 + col ; y = (tuile/16)*8 + ligne
    mov rax,[rbp+RM_I]
    and rax,15
    shl rax,3
    add rax,[rbp+RM_X]
    mov [rbp+RM_X],rax            ; x absolu (col perdue, restauree)
    mov rax,[rbp+RM_I]
    shr rax,4
    shl rax,3
    add rax,[rbp+RM_J]
    mov [rbp+RM_Y],rax
    mov rcx,[rbp+RM_TMP2]
    call RMStorePalXY
    mov rax,[rbp+RM_X]
    and rax,7
    inc rax
    mov [rbp+RM_X],rax            ; colonne suivante
    jmp .colloop
.rownext:
    inc qword [rbp+RM_J]
    jmp .rowloop
.tilenext:
    inc qword [rbp+RM_I]
    jmp .tileloop

; ---------------------------------------------------------------- Falcon XGA
RMXgaBody:
    cmp qword [rbp+RM_LEN],153600
    je .d320
    cmp qword [rbp+RM_LEN],368640
    je .d384
    jmp RMFail
.d320:
    mov qword [rbp+RM_W],320
    mov qword [rbp+RM_H],240
    jmp .check
.d384:
    mov qword [rbp+RM_W],384
    mov qword [rbp+RM_H],480
.check:
    call RMCheck
    cmp eax,1
    jne RMExit
    mov rax,[rbp+RM_W]
    imul rax,[rbp+RM_H]
    mov [rbp+RM_COUNT],rax
    mov qword [rbp+RM_I],0
.loop:
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_COUNT]
    jae RMOk
    shl rax,1
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    shl eax,8
    mov [rbp+RM_TMP],rax
    mov rax,[rbp+RM_I]
    shl rax,1
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax+1]
    or rax,[rbp+RM_TMP]           ; RGB565 BE
    mov [rbp+RM_TMP],rax
    shr rax,11
    and rax,31                    ; R5
    mov rdx,rax
    shl rdx,3
    shr rax,2
    or rdx,rax
    shl rdx,16
    mov [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    shr rax,5
    and rax,63                    ; G6
    mov rdx,rax
    shl rdx,2
    shr rax,4
    or rdx,rax
    shl rdx,8
    or [rbp+RM_TMP2],rdx
    mov rax,[rbp+RM_TMP]
    and rax,31                    ; B5
    mov rdx,rax
    shl rdx,3
    shr rax,2
    or rdx,rax
    or rdx,[rbp+RM_TMP2]
    or edx,0xFF000000
    call RMStoreSeq
    inc qword [rbp+RM_I]
    jmp .loop

; ---------------------------------------------------------------- ZX Spectrum
; Contenu seulement, exactement 6912 octets (voir en-tete).
RMZxBody:
    cmp qword [rbp+RM_LEN],6912
    jne RMFail
    mov qword [rbp+RM_W],256
    mov qword [rbp+RM_H],192
    call RMCheck
    cmp eax,1
    jne RMExit
    lea rcx,[RMZxPal]
    mov edx,16
    call RMPalCopy
    mov qword [rbp+RM_Y],0
.yloop:
    cmp qword [rbp+RM_Y],192
    jae RMOk
    mov qword [rbp+RM_X],0        ; colonne octet 0..31
.xloop:
    cmp qword [rbp+RM_X],32
    jae .ynext
    mov rax,[rbp+RM_Y]
    and rax,0xC0
    shl rax,5
    mov rcx,[rbp+RM_Y]
    and rcx,7
    shl rcx,8
    or rax,rcx
    mov rcx,[rbp+RM_Y]
    and rcx,0x38
    shl rcx,2
    or rax,rcx
    or rax,[rbp+RM_X]
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXA],rax         ; bitmap
    mov rax,[rbp+RM_Y]
    shr rax,3
    shl rax,5
    add rax,[rbp+RM_X]
    add rax,6144
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rax]
    mov [rbp+RM_AUXB],rax         ; attribut
    mov qword [rbp+RM_J],0
.bitloop:
    cmp qword [rbp+RM_J],8
    jae .xnext
    mov rcx,[rbp+RM_AUXB]
    shr rcx,6
    and rcx,1
    shl rcx,3
    mov [rbp+RM_TMP],rcx          ; bright*8
    mov rcx,7
    sub rcx,[rbp+RM_J]
    mov rax,[rbp+RM_AUXA]
    shr rax,cl
    and eax,1
    test eax,eax
    jz .paper
    mov rcx,[rbp+RM_AUXB]
    and rcx,7
    jmp .store
.paper:
    mov rcx,[rbp+RM_AUXB]
    shr rcx,3
    and rcx,7
.store:
    add rcx,[rbp+RM_TMP]
    call RMStorePalSeq
    inc qword [rbp+RM_J]
    jmp .bitloop
.xnext:
    inc qword [rbp+RM_X]
    jmp .xloop
.ynext:
    inc qword [rbp+RM_Y]
    jmp .yloop

; ---------------------------------------------------------------- tables
section .data
; echelle 3 bits arrondie v*255/7
RMScale3: db 0,36,73,109,146,182,219,255
; niveaux bleus SCREEN 8 (2 bits -> 3 bits)
RMSc8Blue: db 0,2,4,7
; palette MSX2 par defaut, triplets R,G,B 0..7
RMMsxDefRgb:
    db 0,0,0, 0,0,0, 1,6,1, 3,7,3, 1,1,7, 2,3,7, 5,1,1, 2,6,7
    db 7,1,1, 7,3,3, 6,6,1, 6,6,4, 1,4,1, 6,2,5, 5,5,5, 7,7,7
; palette TMS9918 (BGRA), valeurs MAME
RMTmsPal:
    dd 0xFF000000,0xFF000000,0xFF21C842,0xFF5EDC78
    dd 0xFF5455ED,0xFF7D76FC,0xFFD4524D,0xFF42EBF5
    dd 0xFFFC5554,0xFFFF7978,0xFFD4C154,0xFFE6CE80
    dd 0xFF21B03B,0xFFC95BBA,0xFFCCCCCC,0xFFFFFFFF
; 27 couleurs firmware CPC (BGRA), niveaux 0/128/255
RMCpcPal:
    dd 0xFF000000,0xFF000080,0xFF0000FF,0xFF800000
    dd 0xFF800080,0xFF8000FF,0xFFFF0000,0xFFFF0080
    dd 0xFFFF00FF,0xFF008000,0xFF008080,0xFF0080FF
    dd 0xFF808000,0xFF808080,0xFF8080FF,0xFFFF8000
    dd 0xFFFF8080,0xFFFF80FF,0xFF00FF00,0xFF00FF80
    dd 0xFF00FFFF,0xFF80FF00,0xFF80FF80,0xFF80FFFF
    dd 0xFFFFFF00,0xFFFFFF80,0xFFFFFFFF
; Apple HGR : noir, violet, vert, orange, bleu, blanc (BGRA)
RMHgrPal:
    dd 0xFF000000,0xFFFF44FD,0xFF14F53C,0xFFFF6A3C
    dd 0xFF14CFFD,0xFFFFFFFF
; NES CHR : rampe grise documentee
RMNesPal:
    dd 0xFF000000,0xFF555555,0xFFAAAAAA,0xFFFFFFFF
; Game Boy DMG : indice 0 le plus clair
RMGbPal:
    dd 0xFF9BBC0F,0xFF8BAC0F,0xFF306230,0xFF0F380F
; ZX Spectrum : 8 normales (205) puis 8 bright (255)
RMZxPal:
    dd 0xFF000000,0xFF0000CD,0xFFCD0000,0xFFCD00CD
    dd 0xFF00CD00,0xFF00CDCD,0xFFCDCD00,0xFFCDCDCD
    dd 0xFF000000,0xFF0000FF,0xFFFF0000,0xFFFF00FF
    dd 0xFF00FF00,0xFF00FFFF,0xFFFFFF00,0xFFFFFFFF
; MAG deplacements copies action 1..15 : paires (lignes, octets)
RMMagDisp:
    db 0,2, 0,4, 0,8, 1,0, 1,2, 2,0, 2,2, 2,4
    db 4,0, 4,2, 4,4, 8,0, 8,2, 8,4, 16,0
section .text

; DecodeRetroMiscExtNative(rcx,rdx,r8d,r9,ext=[rsp+40]) : dispatch
; par extension (point optionnel, casse ignoree), inconnu = retour 4.
DecodeRetroMiscExtNative:
    push rcx
    push rdx
    push r8
    push r9
    mov rax,[rsp+72]
    test rax,rax
    jz .unknown
    cmp byte [rax],'.'
    jne .have
    inc rax
.have:
    lea r10,[RMMiscExtTab]
.loop:
    cmp qword [r10],0
    je .unknown
    mov r11,[r10]
    xor ecx,ecx
.cmp:
    movzx edx,byte [rax+rcx]
    test dl,dl
    jz .endchk
    or edx,0x20
    cmp dl,[r11+rcx]
    jne .next
    jmp .adv
.endchk:
    cmp byte [r11+rcx],0
    je .found
    jmp .next
.adv:
    inc rcx
    cmp rcx,8
    jb .cmp
    jmp .next
.found:
    mov rax,[r10+8]
    pop r9
    pop r8
    pop rdx
    pop rcx
    jmp rax
.next:
    add r10,16
    jmp .loop
.unknown:
    pop r9
    pop r8
    pop rdx
    pop rcx
    mov eax,4
    ret
section .data
RMMiscExtTab:
    dq RMEsc2, DecodeRetroMsxSc2Native
    dq RMEsc6, DecodeRetroMsxSc6Native
    dq RMEsc5, DecodeRetroMsxSc5Native
    dq RMEsc7, DecodeRetroMsxSc7Native
    dq RMEsc8, DecodeRetroMsxSc8Native
    dq RMEge5, DecodeRetroMsxGe5Native
    dq RMEsgx, DecodeSymbosGraphic
    dq RMEcpc, DecodeRetroCpcNative
    dq RMEa2apf, DecodeAppleApf
    dq RMEa2dhgr, DecodeAppleDhr77
    dq RMEa2dhr, DecodeAppleDhr77
    dq RMEa23200, DecodeAppleBrooks77
    dq RMEa2sh3, DecodeAppleBrooks77
    dq RMEhgr, DecodeRetroAppleHgrNative
    dq RMEshr, DecodeRetroAppleShrNative
    dq RMEarv78, DecodePc98Arv78
    dq RMEkty78, DecodePc88Kitty78
    dq RMEkt478, DecodePc88Kitty78
    dq RMEebd78, DecodePc98Ebd78
    dq RMEnl378, DecodePc98Nl378
    dq RMEmki78, DecodeRetroMagNative
    dq RMEmag, DecodeRetroMagNative
    dq RMEchr, DecodeRetroNesChrNative
    dq RMEgbt, DecodeRetroGbTilesNative
    dq RMExga, DecodeRetroFalconXgaNative
    dq 0,0
RMEsc2 db "sc2",0
RMEsc6 db "sc6",0
RMEsc5 db "sc5",0
RMEsc7 db "sc7",0
RMEsc8 db "sc8",0
RMEge5 db "ge5",0
RMEsgx db "sgx",0
RMEcpc db "cpc",0
RMEa2apf db "apf",0
RMEa2dhgr db "dhgr",0
RMEa2dhr db "dhr",0
RMEa23200 db "3200",0
RMEa2sh3 db "sh3",0
RMEhgr db "hgr",0
RMEshr db "shr",0
RMEarv78 db "arv",0
RMEkty78 db "kty",0
RMEkt478 db "kt4",0
RMEebd78 db "ebd",0
RMEnl378 db "nl3",0
RMEmki78 db "mki",0
RMEmag db "mag",0
RMEchr db "chr",0
RMEgbt db "gbt",0
RMExga db "xga",0
section .text

%include "symbos_sgx.inc"
%include "simple_raster78.inc"
%include "kiss_cel92.inc"
