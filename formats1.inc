; ============================================================================
; formats1.inc - decodeurs Netpbm/XBM/XPM/WBMP/RAS/SGI/XWD 100%
; assembleur maison, Haswell x86-64, aucune librairie, aucun appel Windows :
; fonction pure memoire -> BGRA, meme ABI que decoders.inc/pcxpsd.inc
; (rcx=buf, rdx=len, r8d=thumbSize ignore : sortie pleine resolution,
; r9=info ; retour 1 ok, 0 echec, 2 outCap insuffisant (srcW/H poses),
; 3 workCap insuffisant (workNeeded pose), 4 sans decodeur / signature
; non reconnue). Inclure APRES decoders.inc (INF_*, BudgetInit/
; BudgetCharge). Registres preserves : rbx, rbp, rdi, rsi, r12-r15
; (rbp et rdi pousses en prologue, rsi jamais touche).
; Bornes strictes : toute lecture est bornee par len, les dimensions
; par 64 Mpx (67108864) au total, len <= 2 Gio-1. Donnees tronquees =
; echec (jamais d'image partielle rendue), reliquat apres l'image ignore.
; Budget dur : BudgetCharge proportionnel au travail (pixels, jetons
; texte, couleurs, bits XY) ; depassement = retour 0 detail 33.
;
; Detail (info+64) = 50 | contexte<<8, contexte = format :
;   0 inconnu (retour 4), 1 P1, 2 P2, 3 P3, 4 P4, 5 P5, 6 P6, 7 P7/PAM,
;   8 XBM, 9 XPM/PICON, 10 WBMP, 11 RAS, 12 SGI, 13 XWD.
; Octet bas remplace par 16 (outCap), 17 (workCap), 33 (budget) en
; conservant le contexte, comme les autres decodeurs.
; INF_FMT : 'P' Netpbm, 'X' XBM, 'M' XPM, 'W' WBMP, 'R' RAS, 'S' SGI,
; 'D' XWD. INF_SCALE=1. work : 0 sauf RAS depth<=8 (palette 1024 o),
; XPM (table de hachage couleurs, 16 o/entree, taille >= 4*ncolors),
; XWD sans masques depth<=16 avec colormap ((1<<depth)*4 o).
;
; Dispatch par signature/contenu, dans l'ordre : Netpbm P1-P7 (3e octet
; blanc ou '#'), RAS (59A66A95), SGI (01DA), XWD (en-tete BE plausible :
; header_size 100..len, version 7, format 0..2, depth 1/8/16/24/32,
; bpp 1/8/16/24/32), WBMP (type 0, en-tete fixe 0, varints), texte
; ("/* XPM */" ou "static" + chaine dans les 64 Kio -> XPM/PICON ;
; "#define" + "_width" dans les 64 Kio -> XBM), sinon retour 4.
;
; Netpbm : P1/P2/P3 ASCII (commentaires # partout, P1 bits colles ou
; separes acceptes, 1=noir), P4 brut bits MSB (1=noir), P5/P6 bruts
; 1 ou 2 octets BE selon maxval, P7 PAM (WIDTH/HEIGHT/DEPTH/MAXVAL/
; TUPLTYPE jusqu'a ENDHDR ; BLACKANDWHITE[_ALPHA] 0=noir max=blanc,
; GRAYSCALE[_ALPHA], RGB, RGB_ALPHA, TUPLTYPE ALPHA combine, sans
; TUPLTYPE deduit de DEPTH 1..4). maxval 1..65535, mise a l'echelle
; arrondie v*255/maxval, valeurs > maxval bornees. Apres l'en-tete brut,
; un seul blanc separateur (CRLF tolere, commentaire avant le saut de
; ligne tolere).
; XBM : #define *_width/*_height (hotspot ignore), *_bits[] = { ... }
; valeurs 0x.. ou decimales, bits LSB d'abord, 1=noir, stride
; ceil(W/8). Commentaires C /* */ et // toleres dans les valeurs.
; XPM/PICON : chaines C (echappements \" \\ etc. decodes dans les cles
; et les lignes, commentaires /* */ et // hors chaines ignores),
; cpp 1..4, ncolors 1..1048576, hotspot ignore. Couleurs : cle puis
; paires type/valeur, priorite c > g > g4 > m > s ; valeur #RGB,
; #RRGGBB, #RRRGGGBBB, #RRRRGGGGBBBB (echelle arrondie), None/
; transparent (alpha 0), noms X11 rgb.txt (sous-ensemble ~140 noms,
; insensible a la casse/espaces/tirets ; gray/grey = #BEBEBE X11,
; green = #00FF00 X11, maroon/purple valeurs X11 ; aqua/fuchsia/lime/
; olive/silver/teal valeurs CSS), grayN/greyN N=0..100. Nom inconnu =
; echec. Cle de ligne inconnue = echec.
; WBMP type 0 : varints 7 bits BE (5 octets max), en-tete fixe 0 exige
; (extensions refusees), bits MSB, 1=blanc 0=noir, stride ceil(W/8).
; RAS Sun : en-tete BE 32 o, depth 1/4/8/24/32, types 0/1/3 bruts
; (4/5 toleres bruts comme Pillow), 2 RLE (0x80 compte valeur,
; 0x80 0x00 = 0x80 litteral), stride aligne 16 bits. 24/32 bpp :
; BGR(X) sauf type 3 RGB(X), X ignore, alpha 255. Colormap type 1
; planaire R/G/B, type 2 entrelace RGB (hypothese documentee, Pillow
; refuse le type 2) ; sans colormap : rampe de gris (depth 4/8),
; depth 1 bit 1=noir. Index hors palette = noir opaque (palette
; initialisee noir, rampe seulement sans colormap).
; SGI RGB : en-tete 512 o BE, storage 0 brut planaire par canal /
; 1 RLE (tables starttab/lengthtab indexees canal*H+ligne, paquets
; compte 7 bits bpc=1 / 15 bits bpc=2, bit haut = litteral, 0 = fin
; de ligne), bpc 1/2 (16 bits BE mis a l'echelle /65535), dimension
; 1..3, canaux 1=gris, 2=gris+alpha, 3=RGB, 4=RGBA, origine bas-gauche
; (premiere ligne du fichier = bas de l'image), colormap != 0 refuse.
; XWD X11 : en-tete 100 o BE + nom de fenetre + colormap ncolors*12 o
; (pixel/R/G/B 16 bits BE). Format 2 ZPixmap depth 8/16/24/32
; (bpp 8/16/24/32, byte_order MSB/LSB), format 1 XYPixmap et 0
; XYBitmap depth 1/8/16/24/32 (plans du bit de poids fort au faible,
; bitmap_unit 8/16/32, bitmap_bit_order, stride multiple de pad/8
; exige, xoffset en pixels/bits). Couleur : masques R/G/B contigus
; (champ mis a l'echelle par son max) si presents, sinon colormap
; (depth<=16), sinon gris (depth<=16) ou BGR (depth 24/32). Alpha :
; depth 32 = octet de poids fort si les masques ne le couvrent pas,
; sinon 255.
; ============================================================================

; Batch budget : incremente le compteur [rbp-224], charge %2 unites
; tous les %1 items. Ecrase rax seulement (BudgetCharge preserve le
; reste) ; saute a .fail du decodeur principal si budget depasse.
%macro F1BATCH 2
    inc qword [rbp-224]
    cmp qword [rbp-224],%1
    jb %%skip
    mov qword [rbp-224],0
    mov edx,%2
    call F1Charge
    test eax,eax
    jz .fail
%%skip:
%endmacro

; ---------------------------------------------------------------- dispatch
; DecodeFormats1Native(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax
; Locaux : -8 buf, -16 len, -24 info, -32 W, -40 H, -48 pos, -56 ctx,
; -64 fmt, -72 workNeed, -80..-136 p1..p8 (par format), -144 x,
; -152 y, -160 i, -168 j, -176 tmp, -184 tmp2, -192 stride, -200 auxA,
; -208 auxB/maxval, -216 dataOff, -224 compteur batch, -232 strPos,
; -240 strEnd, -248 cle, -256 couleur, -264 rowOff, -272 pixVal,
; -280..-304 echantillons/masques, -312 auxC, -320 auxD, -328..-368
; masques XWD decomposes, -376 tokOff, -384 tokLen, -392 bestPrio.
; -400..-496 : scratch des helpers (jamais vivant chez l'appelant).
DecodeFormats1Native:
    push rbp
    mov rbp,rsp
    sub rsp,512
    push rdi                      ; preserve (rep stosb/d ci-dessous)
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    test r9,r9
    jz .fail0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-24]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],0
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],50
    mov qword [rbp-72],0          ; workNeed
    mov qword [rbp-224],0         ; compteur batch
    mov qword [rbp-48],0          ; pos
    cmp qword [rbp-8],0
    je .fail
    cmp qword [rbp-16],2
    jb .unknown
    cmp qword [rbp-16],2147483647
    ja .fail
    mov rcx,[rbp-8]
    ; --- Netpbm P1-P7
    cmp byte [rcx],'P'
    jne .notpnm
    movzx eax,byte [rcx+1]
    cmp eax,'1'
    jb .notpnm
    cmp eax,'7'
    ja .notpnm
    cmp qword [rbp-16],3
    jb .pnm                       ; "P1" tronque : reconnu, echouera
    movzx eax,byte [rcx+2]
    cmp eax,' '
    je .pnm
    cmp eax,9
    je .pnm
    cmp eax,10
    je .pnm
    cmp eax,13
    je .pnm
    cmp eax,'#'
    je .pnm
    jmp .notpnm
.pnm:
    jmp .netpbm
.notpnm:
    ; --- RAS 59 A6 6A 95
    cmp qword [rbp-16],4
    jb .notras
    cmp dword [rcx],0x956AA659    ; BE lu en LE
    je .ras
.notras:
    ; --- SGI 01 DA
    cmp word [rcx],0xDA01
    je .sgi
    ; --- XWD plausible ?
    cmp qword [rbp-16],100
    jb .notxwd
    xor ecx,ecx
    call F1BE32                   ; header_size
    cmp rax,100
    jb .notxwd
    cmp rax,[rbp-16]
    ja .notxwd
    mov ecx,4
    call F1BE32                   ; version
    cmp rax,7
    jne .notxwd
    mov ecx,8
    call F1BE32                   ; format
    cmp rax,2
    ja .notxwd
    mov ecx,12
    call F1BE32                   ; depth
    cmp rax,1
    je .xwddispdepth
    cmp rax,8
    je .xwddispdepth
    cmp rax,16
    je .xwddispdepth
    cmp rax,24
    je .xwddispdepth
    cmp rax,32
    jne .notxwd
.xwddispdepth:
    mov ecx,44
    call F1BE32                   ; bits_per_pixel
    cmp rax,1
    je .xwd
    cmp rax,8
    je .xwd
    cmp rax,16
    je .xwd
    cmp rax,24
    je .xwd
    cmp rax,32
    je .xwd
.notxwd:
    ; --- WBMP type 0 / en-tete fixe 0
    mov rcx,[rbp-8]
    cmp byte [rcx],0
    jne .text
    cmp byte [rcx+1],0
    je .wbmp
.text:
    ; --- texte : scans bornes a 64 Kio, budget proportionnel
    mov rdx,[rbp-16]
    cmp rdx,65536
    jbe .textcharge
    mov rdx,65536
.textcharge:
    shr rdx,3
    add rdx,1024
    call F1Charge
    test eax,eax
    jz .fail
    mov rax,[rbp-16]
    cmp rax,65536
    jbe .textlimit
    mov rax,65536
.textlimit:
    mov [rbp-176],rax             ; limite scan
    xor ecx,ecx
    lea rdx,[F1StrXpm]
    mov r8,9
    mov r9,[rbp-176]
    call F1FindSub
    cmp rax,-1
    jne .xpm
    xor ecx,ecx
    lea rdx,[F1StrDefine]
    mov r8,7
    mov r9,[rbp-176]
    call F1FindSub
    cmp rax,-1
    je .static
    xor ecx,ecx
    lea rdx,[F1StrWidth]
    mov r8,6
    mov r9,[rbp-176]
    call F1FindSub
    cmp rax,-1
    jne .xbm
.static:
    xor ecx,ecx
    lea rdx,[F1StrStatic]
    mov r8,6
    mov r9,[rbp-176]
    call F1FindSub
    cmp rax,-1
    je .unknown
    mov rcx,rax
    mov edx,'"'
    mov r8,[rbp-176]
    call F1FindByte
    cmp rax,-1
    jne .xpm
.unknown:
    mov eax,4
    jmp .exit
.fail:
    xor eax,eax
    jmp .exit
.fail0:
    xor eax,eax
.exit:
    pop rdi
    leave
    ret

; ------------------------------------------------------------------ Netpbm
; p1=depth/canaux PAM, p2=tupltype, p5=flags PAM, auxA=canaux,
; auxB=maxval, auxC=mapcode (0 gris,1 gris+A,2 RGB,3 RGBA), auxD=bps
.netpbm:
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+1]
    sub eax,'0'                   ; ctx = 1..7
    mov edx,'P'
    call F1SetCtx
    mov qword [rbp-48],2          ; pos
    cmp qword [rbp-56],7
    je .pam
    call F1ParseUInt              ; W
    test rdx,rdx
    jz .fail
    mov [rbp-32],rax
    call F1ParseUInt              ; H
    test rdx,rdx
    jz .fail
    mov [rbp-40],rax
    mov qword [rbp-208],1         ; maxval P1/P4
    mov rax,[rbp-56]
    cmp rax,1
    je .pnmascii1
    cmp rax,4
    je .pnmraw4
    call F1ParseUInt              ; maxval
    test rdx,rdx
    jz .fail
    mov [rbp-208],rax
    cmp rax,1
    jb .fail
    cmp rax,65535
    ja .fail
    mov rax,[rbp-56]
    cmp rax,2
    je .pnmascii
    cmp rax,3
    je .pnmascii
    ; P5/P6 brut
    call F1RawStart
    test eax,eax
    jz .fail
    cmp qword [rbp-56],5
    je .pnmrawgray
    mov qword [rbp-200],3         ; canaux
    mov qword [rbp-312],2         ; map RGB
    jmp .pnmrawsetup
.pnmrawgray:
    mov qword [rbp-200],1
    mov qword [rbp-312],0
.pnmrawsetup:
    mov qword [rbp-320],1         ; bps
    cmp qword [rbp-208],255
    jbe .pnmrawgo
    mov qword [rbp-320],2
.pnmrawgo:
    call F1Check
    cmp eax,1
    jne .exitcode
    jmp .pnmrawloop
.pnmascii:
    cmp qword [rbp-56],2
    je .pnmasciigray
    mov qword [rbp-200],3
    mov qword [rbp-312],2
    jmp .pnmasciigo
.pnmasciigray:
    mov qword [rbp-200],1
    mov qword [rbp-312],0
.pnmasciigo:
    call F1Check
    cmp eax,1
    jne .exitcode
    jmp .pnmasciiloop
.pnmascii1:
    call F1Check
    cmp eax,1
    jne .exitcode
    mov qword [rbp-152],0         ; y
.p1y:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0         ; x
.p1x:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .p1ynext
    F1BATCH 4096,16384
    call F1SkipWS
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    cmp eax,'0'
    je .p1white
    cmp eax,'1'
    jne .fail
    mov edx,0xFF000000            ; 1 = noir
    jmp .p1store
.p1white:
    mov edx,0xFFFFFFFF
.p1store:
    call F1StoreXY
    inc qword [rbp-144]
    jmp .p1x
.p1ynext:
    inc qword [rbp-152]
    jmp .p1y
.pnmraw4:
    call F1RawStart
    test eax,eax
    jz .fail
    call F1Check
    cmp eax,1
    jne .exitcode
    mov rax,[rbp-32]
    add rax,7
    shr rax,3
    mov [rbp-192],rax             ; stride
    imul rax,[rbp-40]
    add rax,[rbp-48]
    cmp rax,[rbp-16]
    ja .fail
    mov qword [rbp-176],0         ; pas d'inversion : 1=noir
    jmp .monomsb                  ; bits MSB (partage WBMP inverse)
.exitcode:
    jmp .exit                     ; eax = 0/2/3 de F1Check
.done:
    mov eax,1
    jmp .exit

; P7 PAM
.pam:
    mov qword [rbp-80],0          ; depth
    mov qword [rbp-88],0          ; tupltype 0=inconnu
    mov qword [rbp-112],0         ; flags W/H/depth/maxval
    mov qword [rbp-208],0         ; maxval
    mov qword [rbp-32],0
    mov qword [rbp-40],0
    mov qword [rbp-160],0         ; jetons en-tete (borne)
.pamloop:
    inc qword [rbp-160]
    cmp qword [rbp-160],4096
    ja .fail
    F1BATCH 64,4096
    call F1PamWord                ; mot -> tokOff/tokLen, eax 1/0
    test eax,eax
    jz .fail
    lea rcx,[F1StrEndhdr]
    mov edx,6
    call F1TokEqCI
    test eax,eax
    jnz .pamend
    lea rcx,[F1StrWidthK]
    mov edx,5
    call F1TokEqCI
    test eax,eax
    jnz .pamw
    lea rcx,[F1StrHeightK]
    mov edx,6
    call F1TokEqCI
    test eax,eax
    jnz .pamh
    lea rcx,[F1StrDepthK]
    mov edx,5
    call F1TokEqCI
    test eax,eax
    jnz .pamd
    lea rcx,[F1StrMaxvalK]
    mov edx,6
    call F1TokEqCI
    test eax,eax
    jnz .pamm
    lea rcx,[F1StrTuplK]
    mov edx,8
    call F1TokEqCI
    test eax,eax
    jnz .pamt
    ; cle inconnue : sauter la ligne
.pamskipline:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    cmp eax,10
    jne .pamskipline
    jmp .pamloop
.pamw:
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-32],rax
    or qword [rbp-112],1
    jmp .pamloop
.pamh:
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-40],rax
    or qword [rbp-112],2
    jmp .pamloop
.pamd:
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-80],rax
    or qword [rbp-112],4
    jmp .pamloop
.pamm:
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-208],rax
    or qword [rbp-112],8
    jmp .pamloop
.pamt:
    call F1PamWord                ; valeur TUPLTYPE
    test eax,eax
    jz .fail
    lea rcx,[F1StrBw]
    mov edx,13
    call F1TokEqCI
    test eax,eax
    jnz .pamt1
    lea rcx,[F1StrBwa]
    mov edx,19
    call F1TokEqCI
    test eax,eax
    jnz .pamt2
    lea rcx,[F1StrGray]
    mov edx,9
    call F1TokEqCI
    test eax,eax
    jnz .pamt3
    lea rcx,[F1StrGraya]
    mov edx,15
    call F1TokEqCI
    test eax,eax
    jnz .pamt4
    lea rcx,[F1StrRgb]
    mov edx,3
    call F1TokEqCI
    test eax,eax
    jnz .pamt5
    lea rcx,[F1StrRgba]
    mov edx,9
    call F1TokEqCI
    test eax,eax
    jnz .pamt6
    lea rcx,[F1StrAlpha]
    mov edx,5
    call F1TokEqCI
    test eax,eax
    jz .pamloop                   ; TUPLTYPE inconnu ignore
    cmp qword [rbp-88],1
    je .pamt2
    cmp qword [rbp-88],3
    je .pamt4
    cmp qword [rbp-88],5
    je .pamt6
    jmp .pamloop
.pamt1:
    mov qword [rbp-88],1
    jmp .pamloop
.pamt2:
    mov qword [rbp-88],2
    jmp .pamloop
.pamt3:
    mov qword [rbp-88],3
    jmp .pamloop
.pamt4:
    mov qword [rbp-88],4
    jmp .pamloop
.pamt5:
    mov qword [rbp-88],5
    jmp .pamloop
.pamt6:
    mov qword [rbp-88],6
    jmp .pamloop
.pamend:
    ; un seul blanc apres ENDHDR (CRLF tolere)
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .pamvalidate
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,13
    je .pamcrlf
    cmp eax,10
    je .pamskip1
    cmp eax,' '
    je .pamskip1
    cmp eax,9
    jne .pamvalidate
.pamskip1:
    inc qword [rbp-48]
    jmp .pamvalidate
.pamcrlf:
    inc qword [rbp-48]
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .pamvalidate
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],10
    jne .pamvalidate
    inc qword [rbp-48]
.pamvalidate:
    cmp qword [rbp-112],15
    jne .fail                     ; WIDTH/HEIGHT/DEPTH/MAXVAL requis
    cmp qword [rbp-80],1
    jb .fail
    cmp qword [rbp-80],4
    ja .fail
    cmp qword [rbp-208],1
    jb .fail
    cmp qword [rbp-208],65535
    ja .fail
    ; coherence tupltype/depth, mapcode
    mov rax,[rbp-88]
    test rax,rax
    jnz .pamtupl
    mov rax,[rbp-80]              ; deduit : 1 gris 2 gris+A 3 RGB 4 RGBA
    dec rax
    mov [rbp-312],rax
    jmp .pamsetup
.pamtupl:
    cmp rax,1
    je .pambw
    cmp rax,2
    je .pambwa
    cmp rax,3
    je .pamgray
    cmp rax,4
    je .pamgraya
    cmp rax,5
    je .pamrgb
    cmp qword [rbp-80],4          ; RGB_ALPHA
    jne .fail
    mov qword [rbp-312],3
    jmp .pamsetup
.pambw:
    cmp qword [rbp-80],1
    jne .fail
    mov qword [rbp-312],0         ; 0=noir max=blanc : comme gris
    jmp .pamsetup
.pambwa:
    cmp qword [rbp-80],2
    jne .fail
    mov qword [rbp-312],1
    jmp .pamsetup
.pamgray:
    cmp qword [rbp-80],1
    jne .fail
    mov qword [rbp-312],0
    jmp .pamsetup
.pamgraya:
    cmp qword [rbp-80],2
    jne .fail
    mov qword [rbp-312],1
    jmp .pamsetup
.pamrgb:
    cmp qword [rbp-80],3
    jne .fail
    mov qword [rbp-312],2
.pamsetup:
    mov rax,[rbp-80]
    mov [rbp-200],rax             ; canaux = depth
    mov qword [rbp-320],1
    cmp qword [rbp-208],255
    jbe .pamgo
    mov qword [rbp-320],2
.pamgo:
    call F1Check
    cmp eax,1
    jne .exitcode
    jmp .pnmrawloop

; brut generique P5/P6/P7 : canaux auxA, bps auxD, maxval auxB
.pnmrawloop:
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    imul rax,[rbp-200]
    imul rax,[rbp-320]
    add rax,[rbp-48]
    cmp rax,[rbp-16]
    ja .fail
    mov qword [rbp-152],0
.pnmrawy:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0
.pnmrawx:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .pnmrawynext
    F1BATCH 8192,8192
    mov qword [rbp-168],0         ; j canal
.pnmrawc:
    mov rax,[rbp-168]
    cmp rax,[rbp-200]
    jae .pnmrawstore
    mov rcx,[rbp-8]
    add rcx,[rbp-48]
    cmp qword [rbp-320],2
    je .pnmraw16
    movzx eax,byte [rcx]
    inc qword [rbp-48]
    jmp .pnmrawscale
.pnmraw16:
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-48],2
.pnmrawscale:
    mov rcx,[rbp-208]
    call F1Scale                  ; rax = 0..255
    mov rcx,rbp
    sub rcx,280
    mov rdx,[rbp-168]
    shl rdx,3
    sub rcx,rdx
    mov [rcx],rax                 ; s[j]
    inc qword [rbp-168]
    jmp .pnmrawc
.pnmrawstore:
    call F1MapSamples             ; -> edx BGRA
    call F1StoreXY
    inc qword [rbp-144]
    jmp .pnmrawx
.pnmrawynext:
    inc qword [rbp-152]
    jmp .pnmrawy

; ASCII generique P2/P3
.pnmasciiloop:
    mov qword [rbp-152],0
.pnmasciiy:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0
.pnmasciix:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .pnmasciiynext
    mov qword [rbp-168],0
.pnmasciic:
    mov rax,[rbp-168]
    cmp rax,[rbp-200]
    jae .pnmasciistore
    F1BATCH 4096,32768
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov rcx,[rbp-208]
    call F1Scale
    mov rcx,rbp
    sub rcx,280
    mov rdx,[rbp-168]
    shl rdx,3
    sub rcx,rdx
    mov [rcx],rax
    inc qword [rbp-168]
    jmp .pnmasciic
.pnmasciistore:
    call F1MapSamples
    call F1StoreXY
    inc qword [rbp-144]
    jmp .pnmasciix
.pnmasciiynext:
    inc qword [rbp-152]
    jmp .pnmasciiy

; mono MSB partage P4 (tmp=0 : 1=noir) et WBMP (tmp=1 : 1=blanc) ;
; pos = debut donnees, stride pose, donnees validees par l'appelant
.monomsb:
    mov qword [rbp-152],0         ; y
.monomy:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0         ; x
.monomx:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .monomynext
    F1BATCH 8192,8192
    mov rax,[rbp-152]
    imul rax,[rbp-192]
    mov rcx,[rbp-144]
    shr rcx,3
    add rax,rcx
    add rax,[rbp-48]
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    mov ecx,[rbp-144]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    xor rax,[rbp-176]             ; tmp : inversion WBMP
    test eax,eax
    jnz .monomblack
    mov edx,0xFFFFFFFF
    jmp .monomstore
.monomblack:
    mov edx,0xFF000000
.monomstore:
    call F1StoreXY
    inc qword [rbp-144]
    jmp .monomx
.monomynext:
    inc qword [rbp-152]
    jmp .monomy

; --------------------------------------------------------------------- XBM
.xbm:
    mov eax,8
    mov edx,'X'
    call F1SetCtx
    mov rdx,[rbp-16]
    shr rdx,3
    add rdx,4096
    call F1Charge                 ; scans _width/_height/_bits
    test eax,eax
    jz .fail
    xor ecx,ecx
    lea rdx,[F1StrWidth]
    mov r8,6
    mov r9,[rbp-16]
    call F1FindSub
    cmp rax,-1
    je .fail
    lea rax,[rax+6]
    mov [rbp-48],rax
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-32],rax
    xor ecx,ecx
    lea rdx,[F1StrHeight]
    mov r8,7
    mov r9,[rbp-16]
    call F1FindSub
    cmp rax,-1
    je .fail
    lea rax,[rax+7]
    mov [rbp-48],rax
    call F1ParseUInt
    test rdx,rdx
    jz .fail
    mov [rbp-40],rax
    call F1Check
    cmp eax,1
    jne .exitcode
    xor ecx,ecx
    lea rdx,[F1StrBits]
    mov r8,5
    mov r9,[rbp-16]
    call F1FindSub
    cmp rax,-1
    je .xbmbrace0
    mov rcx,rax
    jmp .xbmbrace
.xbmbrace0:
    xor ecx,ecx
.xbmbrace:
    mov edx,'{'
    mov r8,[rbp-16]
    call F1FindByte
    cmp rax,-1
    je .fail
    inc rax
    mov [rbp-48],rax              ; pos valeurs
    mov rax,[rbp-32]
    add rax,7
    shr rax,3
    mov [rbp-192],rax             ; stride
    mov rax,[rbp-192]
    imul rax,[rbp-40]
    mov [rbp-160],rax             ; octets restants
    mov qword [rbp-152],0         ; y
    mov qword [rbp-168],0         ; xbyte
.xbmbyte:
    cmp qword [rbp-160],0
    je .done
    F1BATCH 1024,8192
    call F1ParseCNum              ; -> rax valeur, rdx ok
    test rdx,rdx
    jz .fail
    mov [rbp-176],rax             ; octet (bits LSB, 1=noir)
    mov qword [rbp-272],0         ; bit j
.xbmbit:
    cmp qword [rbp-272],8
    jae .xbmbytenext
    mov rax,[rbp-168]
    shl rax,3
    add rax,[rbp-272]
    cmp rax,[rbp-32]
    jae .xbmbytenext
    mov [rbp-144],rax             ; x
    mov rax,[rbp-176]
    mov ecx,[rbp-272]
    shr rax,cl
    and eax,1
    test eax,eax
    jnz .xbmblack
    mov edx,0xFFFFFFFF
    jmp .xbmstore
.xbmblack:
    mov edx,0xFF000000
.xbmstore:
    call F1StoreXY
    inc qword [rbp-272]
    jmp .xbmbit
.xbmbytenext:
    dec qword [rbp-160]
    inc qword [rbp-168]
    mov rax,[rbp-168]
    cmp rax,[rbp-192]
    jb .xbmbyte
    mov qword [rbp-168],0
    inc qword [rbp-152]
    jmp .xbmbyte

; ---------------------------------------------------------------- XPM/PICON
; p1=ncolors, p2=cpp, p3=hashSize, p4=hashMask, auxA=hashShift
.xpm:
    mov eax,9
    mov edx,'M'
    call F1SetCtx
    mov qword [rbp-48],0
    call F1NextQuoted             ; en-tete "W H ncolors cpp"
    test eax,eax
    jz .fail
    call F1ParseUIntStr
    test rdx,rdx
    jz .fail
    mov [rbp-32],rax
    call F1ParseUIntStr
    test rdx,rdx
    jz .fail
    mov [rbp-40],rax
    call F1ParseUIntStr
    test rdx,rdx
    jz .fail
    mov [rbp-80],rax              ; ncolors
    call F1ParseUIntStr
    test rdx,rdx
    jz .fail
    mov [rbp-88],rax              ; cpp
    cmp qword [rbp-80],1
    jb .fail
    cmp qword [rbp-80],1048576
    ja .fail
    cmp qword [rbp-88],1
    jb .fail
    cmp qword [rbp-88],4
    ja .fail
    ; hashSize = puissance de 2 >= 4*ncolors, min 16
    mov qword [rbp-96],16
    mov qword [rbp-200],28        ; shift = 32-log2(size)
.xpmhashsize:
    mov rax,[rbp-80]
    shl rax,2
    cmp [rbp-96],rax
    jae .xpmhashdone
    shl qword [rbp-96],1
    dec qword [rbp-200]
    jmp .xpmhashsize
.xpmhashdone:
    mov rax,[rbp-96]
    dec rax
    mov [rbp-104],rax             ; mask
    mov rax,[rbp-96]
    shl rax,4
    mov [rbp-72],rax              ; workNeed = hashSize*16
    call F1Check
    cmp eax,1
    jne .exitcode
    mov rdx,[rbp-80]
    shl rdx,4
    add rdx,4096
    call F1Charge                 ; definitions couleurs
    test eax,eax
    jz .fail
    ; zero table de hachage
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    mov rcx,[rbp-72]
    xor eax,eax
    push rdi
    rep stosb
    pop rdi
    mov qword [rbp-160],0         ; i couleur
.xpmcolor:
    mov rax,[rbp-160]
    cmp rax,[rbp-80]
    jae .xpmrows
    F1BATCH 64,8192
    call F1NextQuoted
    test eax,eax
    jz .fail
    ; cle : cpp caracteres decodes
    mov qword [rbp-248],0
    mov qword [rbp-168],0         ; j
.xpmkey:
    mov rax,[rbp-168]
    cmp rax,[rbp-88]
    jae .xpmkeydone
    call F1StrChar                ; -> rax char ou -1
    cmp rax,-1
    je .fail
    mov rcx,[rbp-168]
    shl rcx,3
    shl rax,cl
    or [rbp-248],rax
    inc qword [rbp-168]
    jmp .xpmkey
.xpmkeydone:
    ; paires type/valeur : meilleur candidat (prio c4 g3 g4=2 m1 s0)
    mov qword [rbp-392],-1        ; bestPrio
    mov qword [rbp-176],-1        ; curPrio
    mov qword [rbp-184],-1        ; curStart
    mov qword [rbp-312],-1        ; curEnd
.xpmtok:
    ; sauter espaces/tabs dans la chaine
    mov rax,[rbp-232]
    cmp rax,[rbp-240]
    jae .xpmtokend
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .xpmtokskip
    cmp eax,9
    jne .xpmtokstart
.xpmtokskip:
    inc qword [rbp-232]
    jmp .xpmtok
.xpmtokstart:
    mov rax,[rbp-232]
    mov [rbp-264],rax             ; tokStart
.xpmtokscan:
    mov rax,[rbp-232]
    cmp rax,[rbp-240]
    jae .xpmtokhave
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .xpmtokhave
    cmp eax,9
    je .xpmtokhave
    inc qword [rbp-232]
    jmp .xpmtokscan
.xpmtokhave:
    mov rax,[rbp-232]
    mov [rbp-272],rax             ; tokEnd
    sub rax,[rbp-264]             ; longueur jeton
    cmp rax,1
    je .xpmtok1
    cmp rax,2
    je .xpmtok2
    jmp .xpmtokvalue
.xpmtok1:
    mov rcx,[rbp-8]
    add rcx,[rbp-264]
    movzx eax,byte [rcx]
    cmp eax,'c'
    je .xpmprio4
    cmp eax,'g'
    je .xpmprio3
    cmp eax,'m'
    je .xpmprio1
    cmp eax,'s'
    je .xpmprio0
    jmp .xpmtokvalue
.xpmprio4:
    mov qword [rbp-320],4
    jmp .xpmtoktype
.xpmprio3:
    mov qword [rbp-320],3
    jmp .xpmtoktype
.xpmprio1:
    mov qword [rbp-320],1
    jmp .xpmtoktype
.xpmprio0:
    mov qword [rbp-320],0
    jmp .xpmtoktype
.xpmtok2:
    mov rcx,[rbp-8]
    add rcx,[rbp-264]
    cmp byte [rcx],'g'
    jne .xpmtokvalue
    cmp byte [rcx+1],'4'
    jne .xpmtokvalue
    mov qword [rbp-320],2
.xpmtoktype:
    call F1XpmFinalize            ; candidat courant -> meilleur ?
    mov rax,[rbp-320]
    mov [rbp-176],rax             ; curPrio
    mov qword [rbp-184],-1
    mov qword [rbp-312],-1
    jmp .xpmtok
.xpmtokvalue:
    cmp qword [rbp-176],-1
    je .xpmtok                    ; jeton avant tout type : ignore
    cmp qword [rbp-184],-1
    jne .xpmtokvalend
    mov rax,[rbp-264]
    mov [rbp-184],rax             ; curStart
.xpmtokvalend:
    mov rax,[rbp-272]
    mov [rbp-312],rax             ; curEnd
    jmp .xpmtok
.xpmtokend:
    call F1XpmFinalize
    cmp qword [rbp-392],-1
    je .fail
    call F1ColorValue             ; tokOff/tokLen -> rax BGRA ou -1
    cmp rax,-1
    je .fail
    mov [rbp-256],rax
    call F1HashInsert
    test eax,eax
    jz .fail
    inc qword [rbp-160]
    jmp .xpmcolor
.xpmrows:
    mov qword [rbp-152],0         ; y
.xpmrow:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    call F1NextQuoted
    test eax,eax
    jz .fail
    mov qword [rbp-144],0         ; x
.xpmpix:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .xpmrownext
    F1BATCH 8192,16384
    mov qword [rbp-248],0         ; cle
    mov qword [rbp-168],0
.xpmpixkey:
    mov rax,[rbp-168]
    cmp rax,[rbp-88]
    jae .xpmpixlookup
    call F1StrChar
    cmp rax,-1
    je .fail
    mov rcx,[rbp-168]
    shl rcx,3
    shl rax,cl
    or [rbp-248],rax
    inc qword [rbp-168]
    jmp .xpmpixkey
.xpmpixlookup:
    call F1HashLookup             ; -> rax couleur, rdx trouve
    test rdx,rdx
    jz .fail
    mov edx,eax
    call F1StoreXY
    inc qword [rbp-144]
    jmp .xpmpix
.xpmrownext:
    inc qword [rbp-152]
    jmp .xpmrow

; -------------------------------------------------------------------- WBMP
.wbmp:
    mov eax,10
    mov edx,'W'
    call F1SetCtx
    mov qword [rbp-48],0
    call F1Varint                 ; type
    test rdx,rdx
    jz .unknownwbmp
    test rax,rax
    jnz .unknownwbmp              ; type != 0 : pas un WBMP type 0
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],0          ; en-tete fixe (extensions refusees)
    jne .fail
    inc qword [rbp-48]
    call F1Varint                 ; W
    test rdx,rdx
    jz .fail
    mov [rbp-32],rax
    call F1Varint                 ; H
    test rdx,rdx
    jz .fail
    mov [rbp-40],rax
    test rax,rax
    jz .unknownwbmp
    cmp qword [rbp-32],0
    je .unknownwbmp
    call F1Check
    cmp eax,1
    jne .exitcode
    mov rax,[rbp-32]
    add rax,7
    shr rax,3
    mov [rbp-192],rax             ; stride
    imul rax,[rbp-40]
    add rax,[rbp-48]
    cmp rax,[rbp-16]
    ja .fail
    mov qword [rbp-176],1         ; inversion : 1=blanc
    jmp .monomsb
.unknownwbmp:
    mov eax,4                     ; 00 00 ... mais pas un WBMP valide
    jmp .exit

; --------------------------------------------------------------------- RAS
; p1=depth, p2=type, p3=maptype, p4=maplen, p5=srcPos, p6=runLeft,
; p7=runVal, p8=isRLE, auxB=pad ligne
.ras:
    mov eax,11
    mov edx,'R'
    call F1SetCtx
    cmp qword [rbp-16],32
    jb .fail
    mov ecx,4
    call F1BE32
    mov [rbp-32],rax              ; W
    mov ecx,8
    call F1BE32
    mov [rbp-40],rax              ; H
    mov ecx,12
    call F1BE32
    mov [rbp-80],rax              ; depth
    mov ecx,20
    call F1BE32
    mov [rbp-88],rax              ; type
    mov ecx,24
    call F1BE32
    mov [rbp-96],rax              ; maptype
    mov ecx,28
    call F1BE32
    mov [rbp-104],rax             ; maplen
    cmp qword [rbp-80],1
    je .rasdepthok
    cmp qword [rbp-80],4
    je .rasdepthok
    cmp qword [rbp-80],8
    je .rasdepthok
    cmp qword [rbp-80],24
    je .rasdepthok
    cmp qword [rbp-80],32
    jne .fail
.rasdepthok:
    cmp qword [rbp-88],5
    ja .fail                      ; types 0..5 (2=RLE, 3=RGB)
    cmp qword [rbp-96],2
    ja .fail
    mov rax,[rbp-104]
    add rax,32
    cmp rax,[rbp-16]
    ja .fail                      ; colormap hors fichier
    cmp qword [rbp-96],0
    je .raswork
    mov rax,[rbp-104]
    test rax,rax
    jz .raswork
    ; maplen multiple de 3 si colormap presente
    xor edx,edx
    mov rcx,3
    div rcx
    test rdx,rdx
    jnz .fail
.raswork:
    mov qword [rbp-72],0
    cmp qword [rbp-80],8
    ja .rascheck
    mov qword [rbp-72],1024       ; palette BGRA
.rascheck:
    call F1Check
    cmp eax,1
    jne .exitcode
    ; stride aligne 16 bits
    mov rax,[rbp-32]
    imul rax,[rbp-80]
    add rax,15
    shr rax,4
    shl rax,1
    mov [rbp-192],rax             ; stride
    mov rax,[rbp-32]
    imul rax,[rbp-80]
    add rax,7
    shr rax,3                     ; octets utiles/ligne
    mov rcx,[rbp-192]
    sub rcx,rax
    mov [rbp-208],rcx             ; pad 0/1
    mov rax,[rbp-104]
    add rax,32
    mov [rbp-112],rax             ; srcPos
    mov qword [rbp-120],0         ; runLeft
    mov qword [rbp-136],0         ; isRLE
    cmp qword [rbp-88],2
    jne .rasrawcheck
    mov qword [rbp-136],1
    jmp .raspalette
.rasrawcheck:
    mov rax,[rbp-192]
    imul rax,[rbp-40]
    add rax,[rbp-112]
    cmp rax,[rbp-16]
    ja .fail
.raspalette:
    cmp qword [rbp-80],8
    ja .rasrows
    ; palette par defaut : noir opaque, puis rampe/mono sans colormap
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    mov rcx,256
    mov eax,0xFF000000
    push rdi
    rep stosd
    pop rdi
    cmp qword [rbp-96],0
    jne .rascolormap
    cmp qword [rbp-104],0
    jne .rascolormap
    cmp qword [rbp-80],1
    je .rasmono
    mov qword [rbp-160],0         ; rampe de gris 0..255
.rasramp:
    cmp qword [rbp-160],256
    jae .rasrows
    mov rax,[rbp-160]
    mov rdx,rax
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-160]
    shl rdx,16
    or rax,rdx
    or eax,0xFF000000
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-160]
    mov [rcx+rdx*4],eax
    inc qword [rbp-160]
    jmp .rasramp
.rasmono:
    mov rax,[rbp-24]
    mov rax,[rax+INF_WORKPTR]
    mov dword [rax],0xFFFFFFFF    ; bit 0 = blanc
    mov dword [rax+4],0xFF000000  ; bit 1 = noir
    jmp .rasrows
.rascolormap:
    cmp qword [rbp-104],0
    je .rasrows                   ; maptype sans donnees : noir
    mov rax,[rbp-104]
    xor edx,edx
    mov rcx,3
    div rcx
    mov [rbp-176],rax             ; entrees totales
    mov qword [rbp-160],0         ; i
.rascmap:
    mov rax,[rbp-160]
    cmp rax,[rbp-176]
    jae .rasrows
    cmp rax,256
    jae .rasrows
    cmp qword [rbp-96],2
    je .rascmapraw
    ; type 1 planaire : R=map[i], G=map[e+i], B=map[2e+i]
    mov rcx,[rbp-8]
    add rcx,32
    add rcx,[rbp-160]
    movzx eax,byte [rcx]          ; R
    shl eax,16
    mov rcx,[rbp-8]
    add rcx,32
    add rcx,[rbp-176]
    add rcx,[rbp-160]
    movzx edx,byte [rcx]          ; G
    shl edx,8
    or eax,edx
    mov rcx,[rbp-8]
    add rcx,32
    mov rdx,[rbp-176]
    shl rdx,1
    add rcx,rdx
    add rcx,[rbp-160]
    movzx edx,byte [rcx]          ; B
    or eax,edx
    jmp .rascmapstore
.rascmapraw:
    ; type 2 entrelace RGB (hypothese documentee)
    mov rcx,[rbp-160]
    lea rcx,[rcx+rcx*2]
    add rcx,[rbp-8]
    movzx eax,byte [rcx+34]       ; B (32+2)
    movzx edx,byte [rcx+33]       ; G
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+32]       ; R
    shl edx,16
    or eax,edx
.rascmapstore:
    or eax,0xFF000000
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-160]
    mov [rcx+rdx*4],eax
    inc qword [rbp-160]
    jmp .rascmap
.rasrows:
    mov qword [rbp-152],0         ; y
.rasy:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0         ; x
.rasx:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .raspad
    F1BATCH 8192,8192
    cmp qword [rbp-80],1
    je .ras1
    cmp qword [rbp-80],4
    je .ras4
    cmp qword [rbp-80],8
    je .ras8
    cmp qword [rbp-80],24
    je .ras24
    ; 32 bpp : 4 octets, X ignore
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-280],rax
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-288],rax
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-296],rax
    call F1RasByte
    cmp rax,-1
    je .fail
    jmp .rasrgb
.ras24:
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-280],rax
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-288],rax
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-296],rax
.rasrgb:
    cmp qword [rbp-88],3
    je .rasrgbtype                ; type 3 : R,G,B
    ; B,G,R : BGRA = B | G<<8 | R<<16
    mov rax,[rbp-280]
    mov rdx,[rbp-288]
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-296]
    shl rdx,16
    or rax,rdx
    jmp .rasstore
.rasrgbtype:
    mov rax,[rbp-296]             ; B
    mov rdx,[rbp-288]
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-280]
    shl rdx,16
    or rax,rdx
.rasstore:
    or eax,0xFF000000
    mov edx,eax
    call F1StoreXY
    inc qword [rbp-144]
    jmp .rasx
.ras8:
    call F1RasByte
    cmp rax,-1
    je .fail
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov edx,[rcx+rax*4]
    call F1StoreXY
    inc qword [rbp-144]
    jmp .rasx
.ras1:
    mov rax,[rbp-144]
    and rax,7
    jnz .ras1bit
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-176],rax             ; octet courant
.ras1bit:
    mov rax,[rbp-176]
    mov ecx,[rbp-144]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr rax,cl
    and eax,1
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov edx,[rcx+rax*4]
    call F1StoreXY
    inc qword [rbp-144]
    jmp .rasx
.ras4:
    mov rax,[rbp-144]
    and rax,1
    jnz .ras4lo
    call F1RasByte
    cmp rax,-1
    je .fail
    mov [rbp-176],rax
    shr rax,4
    jmp .ras4idx
.ras4lo:
    mov rax,[rbp-176]
    and eax,15
.ras4idx:
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov edx,[rcx+rax*4]
    call F1StoreXY
    inc qword [rbp-144]
    jmp .rasx
.raspad:
    mov qword [rbp-168],0
.raspadloop:
    mov rax,[rbp-168]
    cmp rax,[rbp-208]
    jae .rasynext
    call F1RasByte
    cmp rax,-1
    je .fail
    inc qword [rbp-168]
    jmp .raspadloop
.rasynext:
    inc qword [rbp-152]
    jmp .rasy

; --------------------------------------------------------------------- SGI
; p1=storage, p2=bpc, p3=canaux, auxA=canal, auxB=ligne fichier
.sgi:
    mov eax,12
    mov edx,'S'
    call F1SetCtx
    cmp qword [rbp-16],512
    jb .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+2]
    mov [rbp-80],rax              ; storage
    cmp rax,1
    ja .fail
    movzx eax,byte [rcx+3]
    mov [rbp-88],rax              ; bpc
    cmp rax,1
    je .sgibpcok
    cmp rax,2
    jne .fail
.sgibpcok:
    mov ecx,4
    call F1BE16                   ; dimension
    mov [rbp-176],rax
    cmp rax,1
    jb .fail
    cmp rax,3
    ja .fail
    mov ecx,6
    call F1BE16
    mov [rbp-32],rax              ; W
    mov ecx,8
    call F1BE16
    mov [rbp-40],rax              ; H
    mov ecx,10
    call F1BE16
    mov [rbp-96],rax              ; canaux
    cmp qword [rbp-176],1
    jne .sgidim2
    mov qword [rbp-40],1
    mov qword [rbp-96],1
    jmp .sgidimsdone
.sgidim2:
    cmp qword [rbp-176],2
    jne .sgidimsdone
    mov qword [rbp-96],1
.sgidimsdone:
    cmp qword [rbp-96],1
    jb .fail
    cmp qword [rbp-96],4
    ja .fail
    mov ecx,104
    call F1BE32                   ; colormap
    test rax,rax
    jnz .fail
    call F1Check
    cmp eax,1
    jne .exitcode
    ; sortie initialisee noir opaque (alpha ecrase si canal alpha)
    mov rax,[rbp-24]
    mov rdi,[rax+INF_OUTPTR]
    mov rcx,[rbp-32]
    imul rcx,[rbp-40]
    mov eax,0xFF000000
    push rdi
    rep stosd
    pop rdi
    cmp qword [rbp-80],1
    je .sgirle
    ; brut planaire : canal, ligne fichier (bas->haut), x
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    imul rax,[rbp-96]
    imul rax,[rbp-88]
    add rax,512
    cmp rax,[rbp-16]
    ja .fail
    mov qword [rbp-48],512        ; pos
    mov qword [rbp-200],0         ; canal
.sgirawc:
    mov rax,[rbp-200]
    cmp rax,[rbp-96]
    jae .done
    mov qword [rbp-208],0         ; ligne fichier
.sgirawrow:
    mov rax,[rbp-208]
    cmp rax,[rbp-40]
    jae .sgirawcnext
    mov rax,[rbp-40]
    dec rax
    sub rax,[rbp-208]
    mov [rbp-152],rax             ; y image
    mov qword [rbp-144],0         ; x
.sgirawx:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .sgirawrownext
    F1BATCH 8192,4096
    mov rcx,[rbp-8]
    add rcx,[rbp-48]
    cmp qword [rbp-88],2
    je .sgiraw16
    movzx eax,byte [rcx]
    inc qword [rbp-48]
    jmp .sgirawstore
.sgiraw16:
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-48],2
    mov ecx,65535
    call F1Scale
.sgirawstore:
    mov [rbp-176],rax             ; valeur 0..255
    call F1SgiStore
    inc qword [rbp-144]
    jmp .sgirawx
.sgirawrownext:
    inc qword [rbp-208]
    jmp .sgirawrow
.sgirawcnext:
    inc qword [rbp-200]
    jmp .sgirawc
.sgirle:
    mov rax,[rbp-96]
    imul rax,[rbp-40]
    shl rax,3                     ; 2 tables * 4 o * canaux * H
    add rax,512
    cmp rax,[rbp-16]
    ja .fail
    mov [rbp-216],rax             ; fin des tables
    mov qword [rbp-200],0         ; canal
.sgirlec:
    mov rax,[rbp-200]
    cmp rax,[rbp-96]
    jae .done
    mov qword [rbp-208],0         ; ligne fichier
.sgirlerow:
    mov rax,[rbp-208]
    cmp rax,[rbp-40]
    jae .sgirlecnext
    mov rax,[rbp-40]
    dec rax
    sub rax,[rbp-208]
    mov [rbp-152],rax             ; y
    ; index table = canal*H + ligne
    mov rax,[rbp-200]
    imul rax,[rbp-40]
    add rax,[rbp-208]
    mov [rbp-160],rax             ; idx
    shl rax,2
    lea rcx,[rax+512]
    call F1BE32                   ; starttab[idx]
    mov [rbp-48],rax              ; pos paquets
    mov rax,[rbp-96]
    imul rax,[rbp-40]
    shl rax,2
    add rax,512
    mov rcx,[rbp-160]
    shl rcx,2
    add rcx,rax
    call F1BE32                   ; lengthtab[idx]
    add rax,[rbp-48]
    mov [rbp-264],rax             ; fin ligne RLE
    cmp qword [rbp-48],0
    je .fail
    mov rax,[rbp-264]
    cmp rax,[rbp-16]
    ja .fail
    mov rax,[rbp-48]
    cmp rax,[rbp-264]
    ja .fail
    mov qword [rbp-144],0         ; x
.sgipacket:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .sgirlerownext            ; ligne pleine (reliquat ignore)
    mov rax,[rbp-48]
    add rax,[rbp-88]
    cmp rax,[rbp-264]
    ja .fail                      ; paquets epuises, ligne incomplete
    mov rcx,[rbp-8]
    add rcx,[rbp-48]
    cmp qword [rbp-88],2
    je .sgipacket16
    movzx eax,byte [rcx]
    inc qword [rbp-48]
    mov edx,eax
    and edx,0x7F
    mov [rbp-272],rdx             ; n
    and eax,0x80
    mov [rbp-320],rax             ; litteral ?
    jmp .sgipacketgo
.sgipacket16:
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-48],2
    mov edx,eax
    and edx,0x7FFF
    mov [rbp-272],rdx
    and eax,0x8000
    mov [rbp-320],rax
.sgipacketgo:
    cmp qword [rbp-272],0
    je .sgipacketend
    mov rax,[rbp-144]
    add rax,[rbp-272]
    cmp rax,[rbp-32]
    ja .fail                      ; depasse la largeur
    cmp qword [rbp-320],0
    jne .sgiliteral
    ; repetition : un echantillon
    mov rax,[rbp-48]
    add rax,[rbp-88]
    cmp rax,[rbp-264]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-48]
    cmp qword [rbp-88],2
    je .sgirep16
    movzx eax,byte [rcx]
    inc qword [rbp-48]
    jmp .sgirepstore
.sgirep16:
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-48],2
    mov ecx,65535
    call F1Scale
.sgirepstore:
    mov [rbp-176],rax
    mov rax,[rbp-272]
    mov [rbp-184],rax             ; restant
.sgireploop:
    cmp qword [rbp-184],0
    je .sgipacket
    F1BATCH 8192,4096
    call F1SgiStore
    inc qword [rbp-144]
    dec qword [rbp-184]
    jmp .sgireploop
.sgiliteral:
    mov rax,[rbp-272]
    imul rax,[rbp-88]
    add rax,[rbp-48]
    cmp rax,[rbp-264]
    ja .fail
    mov rax,[rbp-272]
    mov [rbp-184],rax
.sgililloop:
    cmp qword [rbp-184],0
    je .sgipacket
    F1BATCH 8192,4096
    mov rcx,[rbp-8]
    add rcx,[rbp-48]
    cmp qword [rbp-88],2
    je .sgilit16
    movzx eax,byte [rcx]
    inc qword [rbp-48]
    jmp .sgilitstore
.sgilit16:
    movzx eax,byte [rcx]
    shl eax,8
    movzx edx,byte [rcx+1]
    or eax,edx
    add qword [rbp-48],2
    mov ecx,65535
    call F1Scale
.sgilitstore:
    mov [rbp-176],rax
    call F1SgiStore
    inc qword [rbp-144]
    dec qword [rbp-184]
    jmp .sgililloop
.sgipacketend:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jne .fail                     ; fin de ligne prematuree
.sgirlerownext:
    inc qword [rbp-208]
    jmp .sgirlerow
.sgirlecnext:
    inc qword [rbp-200]
    jmp .sgirlec

; --------------------------------------------------------------------- XWD
; p1=headerSize, p2=format, p3=depth, p4=xoffset, p5=byteOrder,
; p6=bitmapUnit, p7=bitOrder, p8=bitmapPad, stride=bytesPerLine,
; auxA=bpp, auxB=visualClass, tmp=tableEntries, tmp2=hasTable,
; masques -280/-288/-296, -304 bitsPerRGB, -312 colormapEntries,
; -320 ncolors, dataOff, masques decomposes -328..-368
.xwd:
    mov eax,13
    mov edx,'D'
    call F1SetCtx
    cmp qword [rbp-16],100
    jb .fail
    xor ecx,ecx
    call F1BE32
    mov [rbp-80],rax              ; headerSize
    cmp rax,100
    jb .fail
    cmp rax,[rbp-16]
    ja .fail
    mov ecx,4
    call F1BE32
    cmp rax,7
    jne .fail
    mov ecx,8
    call F1BE32
    mov [rbp-88],rax              ; format
    cmp rax,2
    ja .fail
    mov ecx,12
    call F1BE32
    mov [rbp-96],rax              ; depth
    mov ecx,16
    call F1BE32
    mov [rbp-32],rax              ; W
    mov ecx,20
    call F1BE32
    mov [rbp-40],rax              ; H
    mov ecx,24
    call F1BE32
    mov [rbp-104],rax             ; xoffset
    cmp rax,1048576
    ja .fail
    mov ecx,28
    call F1BE32
    mov [rbp-112],rax             ; byteOrder
    cmp rax,1
    ja .fail
    mov ecx,32
    call F1BE32
    mov [rbp-120],rax             ; bitmapUnit
    mov ecx,36
    call F1BE32
    mov [rbp-128],rax             ; bitOrder
    cmp rax,1
    ja .fail
    mov ecx,40
    call F1BE32
    mov [rbp-136],rax             ; bitmapPad
    mov ecx,44
    call F1BE32
    mov [rbp-200],rax             ; bpp
    mov ecx,48
    call F1BE32
    mov [rbp-192],rax             ; bytesPerLine
    mov ecx,52
    call F1BE32
    mov [rbp-208],rax             ; visualClass
    mov ecx,56
    call F1BE32
    mov [rbp-280],rax             ; redMask
    mov ecx,60
    call F1BE32
    mov [rbp-288],rax             ; greenMask
    mov ecx,64
    call F1BE32
    mov [rbp-296],rax             ; blueMask
    mov ecx,68
    call F1BE32
    mov [rbp-304],rax             ; bitsPerRGB
    mov ecx,72
    call F1BE32
    mov [rbp-312],rax             ; colormapEntries
    mov ecx,76
    call F1BE32
    mov [rbp-320],rax             ; ncolors
    cmp qword [rbp-320],1048576
    ja .fail
    ; depth / bpp / unit / pad valides
    cmp qword [rbp-96],1
    je .xwddepthok
    cmp qword [rbp-96],8
    je .xwddepthok
    cmp qword [rbp-96],16
    je .xwddepthok
    cmp qword [rbp-96],24
    je .xwddepthok
    cmp qword [rbp-96],32
    jne .fail
.xwddepthok:
    cmp qword [rbp-200],1
    je .xwdbppok
    cmp qword [rbp-200],8
    je .xwdbppok
    cmp qword [rbp-200],16
    je .xwdbppok
    cmp qword [rbp-200],24
    je .xwdbppok
    cmp qword [rbp-200],32
    jne .fail
.xwdbppok:
    cmp qword [rbp-88],2
    jne .xwdxycheck
    mov rax,[rbp-200]
    cmp rax,[rbp-96]
    jb .fail                      ; ZPixmap : bpp >= depth
    cmp qword [rbp-96],1
    je .xwdunitcheck
    cmp qword [rbp-200],8
    jb .fail
    jmp .xwdunitcheck
.xwdxycheck:
    cmp qword [rbp-88],0
    jne .xwdunitcheck
    cmp qword [rbp-96],1
    jne .fail                     ; XYBitmap : depth 1
.xwdunitcheck:
    cmp qword [rbp-120],8
    je .xwdunitok
    cmp qword [rbp-120],16
    je .xwdunitok
    cmp qword [rbp-120],32
    jne .fail
.xwdunitok:
    cmp qword [rbp-136],8
    je .xwdpadok
    cmp qword [rbp-136],16
    je .xwdpadok
    cmp qword [rbp-136],32
    jne .fail
.xwdpadok:
    ; dataOff = headerSize + ncolors*12
    mov rax,[rbp-320]
    imul rax,12
    add rax,[rbp-80]
    mov [rbp-216],rax
    cmp rax,[rbp-16]
    ja .fail
    ; masques : tous nuls ou tous presents et contigus
    mov rax,[rbp-280]
    or rax,[rbp-288]
    or rax,[rbp-296]
    mov [rbp-176],rax             ; tmp = union masques (provisoire)
    test rax,rax
    jz .xwdtablework
    cmp qword [rbp-280],0
    je .fail
    cmp qword [rbp-288],0
    je .fail
    cmp qword [rbp-296],0
    je .fail
    mov rcx,[rbp-280]
    call F1MaskInfo               ; rax shift, rdx bits, r8 max
    test rdx,rdx
    jz .fail
    mov [rbp-328],rax
    mov [rbp-336],r8
    mov rcx,[rbp-288]
    call F1MaskInfo
    test rdx,rdx
    jz .fail
    mov [rbp-344],rax
    mov [rbp-352],r8
    mov rcx,[rbp-296]
    call F1MaskInfo
    test rdx,rdx
    jz .fail
    mov [rbp-360],rax
    mov [rbp-368],r8
    mov qword [rbp-72],0          ; pas de table
    mov qword [rbp-184],0         ; hasTable
    jmp .xwdcheck
.xwdtablework:
    mov qword [rbp-72],0
    mov qword [rbp-184],0
    cmp qword [rbp-320],0
    je .xwdcheck
    cmp qword [rbp-96],16
    ja .xwdcheck                  ; depth 24/32 sans masques : BGR
    mov ecx,[rbp-96]
    mov eax,1
    shl rax,cl
    mov [rbp-176],rax             ; tableEntries (ecrase union=0)
    shl rax,2
    mov [rbp-72],rax              ; workNeed
    mov qword [rbp-184],1
    jmp .xwdcheck2
.xwdcheck:
    mov qword [rbp-176],0         ; tableEntries (masques presents)
.xwdcheck2:
    call F1Check
    cmp eax,1
    jne .exitcode
    ; stride / donnees
    cmp qword [rbp-88],2
    je .xwdzstride
    ; XY : stride >= ceil((xoffset+W)/8), multiple de pad/8, unit<=pad
    mov rax,[rbp-120]
    cmp rax,[rbp-136]
    ja .fail
    mov rax,[rbp-104]
    add rax,[rbp-32]
    add rax,7
    shr rax,3
    cmp [rbp-192],rax
    jb .fail
    mov rax,[rbp-136]
    shr rax,3                     ; pad octets
    mov rcx,rax
    mov rax,[rbp-192]
    xor edx,edx
    div rcx
    test rdx,rdx
    jnz .fail
    mov rax,[rbp-192]
    imul rax,[rbp-40]
    imul rax,[rbp-96]             ; plans = depth
    add rax,[rbp-216]
    cmp rax,[rbp-16]
    ja .fail
    jmp .xwdcmap
.xwdzstride:
    cmp qword [rbp-200],1
    je .xwdzstride1
    mov rax,[rbp-104]
    add rax,[rbp-32]
    imul rax,[rbp-200]
    add rax,7
    shr rax,3
    cmp [rbp-192],rax
    jb .fail
    mov rax,[rbp-192]
    imul rax,[rbp-40]
    add rax,[rbp-216]
    cmp rax,[rbp-16]
    ja .fail
    jmp .xwdcmap
.xwdzstride1:
    mov rax,[rbp-104]
    add rax,[rbp-32]
    add rax,7
    shr rax,3
    cmp [rbp-192],rax
    jb .fail
    mov rax,[rbp-192]
    imul rax,[rbp-40]
    add rax,[rbp-216]
    cmp rax,[rbp-16]
    ja .fail
.xwdcmap:
    cmp qword [rbp-184],0
    je .xwdrows
    ; table colormap initialisee noir opaque
    mov rax,[rbp-24]
    mov rdi,[rax+INF_WORKPTR]
    mov rcx,[rbp-176]
    mov eax,0xFF000000
    push rdi
    rep stosd
    pop rdi
    mov qword [rbp-160],0         ; i
.xwdcmaploop:
    mov rax,[rbp-160]
    cmp rax,[rbp-320]
    jae .xwdrows
    F1BATCH 4096,8192
    mov rax,[rbp-160]
    imul rax,12
    add rax,[rbp-80]
    mov [rbp-264],rax             ; offset entree
    mov rcx,rax
    call F1BE32                   ; pixel
    cmp rax,[rbp-176]
    jae .xwdcmapnext
    mov [rbp-272],rax             ; index
    mov rcx,[rbp-264]
    add rcx,4
    call F1BE16                   ; R16
    mov ecx,65535
    call F1Scale
    shl rax,16
    mov [rbp-256],rax             ; couleur partielle
    mov rcx,[rbp-264]
    add rcx,6
    call F1BE16                   ; G16
    mov ecx,65535
    call F1Scale
    shl rax,8
    or [rbp-256],rax
    mov rcx,[rbp-264]
    add rcx,8
    call F1BE16                   ; B16
    mov ecx,65535
    call F1Scale
    or rax,[rbp-256]
    or eax,0xFF000000
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-272]
    mov [rcx+rdx*4],eax
.xwdcmapnext:
    inc qword [rbp-160]
    jmp .xwdcmaploop
.xwdrows:
    mov qword [rbp-152],0         ; y
.xwdy:
    mov rax,[rbp-152]
    cmp rax,[rbp-40]
    jae .done
    mov qword [rbp-144],0         ; x
.xwdx:
    mov rax,[rbp-144]
    cmp rax,[rbp-32]
    jae .xwdynext
    ; budget : XY coute depth bits/pixel
    cmp qword [rbp-88],2
    je .xwdbatchz
    mov rax,[rbp-96]
    add [rbp-224],rax
    cmp qword [rbp-224],65536
    jb .xwdvalue
    mov qword [rbp-224],0
    mov edx,16384
    call F1Charge
    test eax,eax
    jz .fail
    jmp .xwdvalue
.xwdbatchz:
    F1BATCH 8192,8192
.xwdvalue:
    cmp qword [rbp-88],2
    je .xwdzvalue
    ; XY : plans du bit fort au faible
    mov qword [rbp-272],0         ; valeur
    mov qword [rbp-160],0         ; plan i
.xwdplane:
    mov rax,[rbp-160]
    cmp rax,[rbp-96]
    jae .xwdcolor
    imul rax,[rbp-40]
    add rax,[rbp-152]
    imul rax,[rbp-192]
    add rax,[rbp-216]
    mov [rbp-264],rax             ; rowOff plan
    mov rax,[rbp-104]
    add rax,[rbp-144]
    mov [rbp-376],rax             ; bitPos (tokOff reutilise)
    call F1XwdBit                 ; -> rax bit
    mov rcx,[rbp-96]
    dec rcx
    sub rcx,[rbp-160]
    shl rax,cl
    or [rbp-272],rax
    inc qword [rbp-160]
    jmp .xwdplane
.xwdzvalue:
    cmp qword [rbp-200],1
    je .xwdzbit
    mov rax,[rbp-152]
    imul rax,[rbp-192]
    add rax,[rbp-216]
    mov [rbp-264],rax             ; rowOff
    mov rax,[rbp-104]
    add rax,[rbp-144]
    mov rcx,[rbp-200]
    shr rcx,3                     ; octets/pixel
    imul rax,rcx
    add rax,[rbp-264]
    mov [rbp-376],rax             ; offset pixel
    mov qword [rbp-272],0         ; valeur
    mov qword [rbp-160],0         ; i octet
.xwdzbyte:
    mov rax,[rbp-200]
    shr rax,3
    cmp [rbp-160],rax
    jae .xwdcolor
    mov rcx,[rbp-8]
    add rcx,[rbp-376]
    add rcx,[rbp-160]
    movzx eax,byte [rcx]
    cmp qword [rbp-112],1
    je .xwdzmsb
    mov rcx,[rbp-160]
    shl rcx,3
    shl rax,cl                    ; LSBFirst
    or [rbp-272],rax
    jmp .xwdzbytenext
.xwdzmsb:
    mov rdx,[rbp-272]
    shl rdx,8
    or rdx,rax
    mov [rbp-272],rdx
.xwdzbytenext:
    inc qword [rbp-160]
    jmp .xwdzbyte
.xwdzbit:
    mov rax,[rbp-152]
    imul rax,[rbp-192]
    add rax,[rbp-216]
    mov [rbp-264],rax
    mov rax,[rbp-104]
    add rax,[rbp-144]
    mov [rbp-376],rax
    call F1XwdBit
    mov [rbp-272],rax
.xwdcolor:
    ; masques ?
    mov rax,[rbp-280]
    or rax,[rbp-288]
    or rax,[rbp-296]
    test rax,rax
    jnz .xwdmasks
    cmp qword [rbp-184],0
    jne .xwdtable
    cmp qword [rbp-96],16
    ja .xwdbgr
    ; gris : valeur / (2^depth-1)
    mov ecx,[rbp-96]
    mov eax,1
    shl rax,cl
    dec rax
    mov rcx,rax
    mov rax,[rbp-272]
    call F1Scale
    mov rdx,rax
    shl rdx,8
    or rax,rdx
    mov rdx,rax
    and rdx,0xFF
    shl rdx,16
    or rax,rdx
    or eax,0xFF000000
    mov edx,eax
    call F1StoreXY
    jmp .xwdxnext
.xwdtable:
    mov rax,[rbp-272]
    mov rcx,[rbp-176]
    dec rcx
    and rax,rcx                   ; index borne a la table
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov edx,[rcx+rax*4]
    call F1StoreXY
    jmp .xwdxnext
.xwdbgr:
    mov rax,[rbp-272]
    and eax,0xFFFFFF
    or eax,0xFF000000
    cmp qword [rbp-96],32
    jne .xwdbgrstore
    mov rax,[rbp-272]             ; alpha = octet fort
.xwdbgrstore:
    mov edx,eax
    call F1StoreXY
    jmp .xwdxnext
.xwdmasks:
    mov rax,[rbp-272]
    and rax,[rbp-280]
    mov rcx,[rbp-328]
    shr rax,cl
    mov rcx,[rbp-336]
    call F1Scale
    shl rax,16
    mov [rbp-256],rax
    mov rax,[rbp-272]
    and rax,[rbp-288]
    mov rcx,[rbp-344]
    shr rax,cl
    mov rcx,[rbp-352]
    call F1Scale
    shl rax,8
    or [rbp-256],rax
    mov rax,[rbp-272]
    and rax,[rbp-296]
    mov rcx,[rbp-360]
    shr rax,cl
    mov rcx,[rbp-368]
    call F1Scale
    or rax,[rbp-256]
    or eax,0xFF000000
    cmp qword [rbp-96],32
    jne .xwdmaskstore
    mov rcx,[rbp-280]
    or rcx,[rbp-288]
    or rcx,[rbp-296]
    test ecx,0xFF000000
    jnz .xwdmaskstore             ; masques couvrent l'octet fort
    and eax,0x00FFFFFF
    mov rdx,[rbp-272]
    and edx,0xFF000000
    or eax,edx                    ; alpha octet fort
.xwdmaskstore:
    mov edx,eax
    call F1StoreXY
.xwdxnext:
    inc qword [rbp-144]
    jmp .xwdx
.xwdynext:
    inc qword [rbp-152]
    jmp .xwdy

; ------------------------------------------------------------------ helpers
; Convention : rbp = cadre DecodeFormats1Native, scratch [rbp-400..].
; Aucun helper ne touche rbx/rdi/rsi/r12-r15 (rdi/rsi pousses si rep).

; F1Charge(rdx=unites) -> eax 1/0 (BudgetCharge, detail 33 si depasse)
F1Charge:
    mov rcx,[rbp-24]
    jmp BudgetCharge

; F1SetCtx(rax=contexte, rdx=fmt) : detail=50|ctx<<8, INF_FMT
F1SetCtx:
    mov [rbp-56],rax
    mov [rbp-64],rdx
    shl rax,8
    or rax,50
    mov rcx,[rbp-24]
    mov [rcx+INF_DETAIL],eax
    mov [rcx+INF_FMT],edx
    ret

; F1Check : W/H valides (<=64 Mpx), src/out/scale/fmt/detail poses,
; outCap -> 2, workNeed -> 3, budget initial -> 0 si depasse, sinon 1.
F1Check:
    mov rcx,[rbp-24]
    mov eax,[rbp-32]
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,[rbp-40]
    mov [rcx+INF_SRCH],eax
    mov [rcx+INF_OUTH],eax
    mov dword [rcx+INF_SCALE],1
    mov rax,[rbp-64]
    mov [rcx+INF_FMT],eax
    mov rax,[rbp-56]
    shl rax,8
    or rax,50
    mov [rcx+INF_DETAIL],eax
    mov rax,[rbp-72]
    mov [rcx+INF_WORKNEED],rax
    cmp qword [rbp-32],0
    je .fail
    cmp qword [rbp-40],0
    je .fail
    cmp qword [rbp-32],67108864
    ja .fail
    cmp qword [rbp-40],67108864
    ja .fail
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    cmp rax,67108864
    ja .fail
    shl rax,2                     ; octets sortie
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    mov rax,[rbp-72]
    cmp rax,[rcx+INF_WORKSIZE]
    ja .worksmall
    mov rdx,[rbp-32]
    imul rdx,[rbp-40]
    shr rdx,1
    mov rax,[rbp-16]
    shr rax,4
    add rdx,rax
    add rdx,8192
    call F1Charge
    test eax,eax
    jz .fail
    mov eax,1
    ret
.outsmall:
    mov rcx,[rbp-24]
    mov byte [rcx+INF_DETAIL],16
    mov eax,2
    ret
.worksmall:
    mov rcx,[rbp-24]
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    ret
.fail:
    xor eax,eax
    ret

; F1StoreXY(edx=BGRA) : pixel (x=[rbp-144], y=[rbp-152])
F1StoreXY:
    mov rax,[rbp-152]
    imul rax,[rbp-32]
    add rax,[rbp-144]
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_OUTPTR]
    mov [rcx+rax*4],edx
    ret

; F1SkipWS : blancs et commentaires # jusqu'a fin de ligne, pos avance
F1SkipWS:
.loop:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .done
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .skip
    cmp eax,9
    je .skip
    cmp eax,10
    je .skip
    cmp eax,13
    je .skip
    cmp eax,11
    je .skip
    cmp eax,12
    je .skip
    cmp eax,'#'
    je .comment
.done:
    ret
.skip:
    inc qword [rbp-48]
    jmp .loop
.comment:
    inc qword [rbp-48]
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .done
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],10
    jne .comment
    jmp .loop

; F1ParseUInt -> rax valeur, rdx 1 ok / 0 echec (cap 999999999)
F1ParseUInt:
    call F1SkipWS
    xor eax,eax
    xor r8d,r8d                   ; chiffres lus
.loop:
    mov rcx,[rbp-48]
    cmp rcx,[rbp-16]
    jae .end
    mov rdx,[rbp-8]
    movzx edx,byte [rdx+rcx]
    cmp edx,'0'
    jb .end
    cmp edx,'9'
    ja .end
    cmp rax,99999999
    ja .fail
    imul rax,10
    lea rax,[rax+rdx-48]
    inc qword [rbp-48]
    inc r8
    jmp .loop
.end:
    test r8,r8
    jz .fail
    mov edx,1
    ret
.fail:
    xor eax,eax
    xor edx,edx
    ret

; F1ParseUIntStr : idem dans la chaine [strPos,strEnd)
F1ParseUIntStr:
.skip:
    mov rax,[rbp-232]
    cmp rax,[rbp-240]
    jae .digits
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .skip1
    cmp eax,9
    jne .digits
.skip1:
    inc qword [rbp-232]
    jmp .skip
.digits:
    xor eax,eax
    xor r8d,r8d
.loop:
    mov rcx,[rbp-232]
    cmp rcx,[rbp-240]
    jae .end
    mov rdx,[rbp-8]
    movzx edx,byte [rdx+rcx]
    cmp edx,'0'
    jb .end
    cmp edx,'9'
    ja .end
    cmp rax,99999999
    ja .fail
    imul rax,10
    lea rax,[rax+rdx-48]
    inc qword [rbp-232]
    inc r8
    jmp .loop
.end:
    test r8,r8
    jz .fail
    mov edx,1
    ret
.fail:
    xor eax,eax
    xor edx,edx
    ret

; F1RawStart : separateur unique avant raster brut Netpbm -> eax 1/0
F1RawStart:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,10
    je .skip1
    cmp eax,13
    je .cr
    cmp eax,' '
    je .spaces
    cmp eax,9
    je .spaces
.fail:
    xor eax,eax
    ret
.skip1:
    inc qword [rbp-48]
    mov eax,1
    ret
.cr:
    inc qword [rbp-48]
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .ok
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],10
    jne .ok
    inc qword [rbp-48]
.ok:
    mov eax,1
    ret
.spaces:
    mov r8,[rbp-48]               ; scan espaces/tabs
.scan:
    cmp r8,[rbp-16]
    jae .skip1
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+r8]
    cmp eax,' '
    je .scan1
    cmp eax,9
    je .scan1
    cmp eax,'#'
    je .comment
    jmp .skip1                    ; un seul blanc separateur
.scan1:
    inc r8
    jmp .scan
.comment:
    mov [rbp-48],r8
.cloop:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    cmp eax,10
    jne .cloop
    mov eax,1
    ret

; F1PamWord : mot [A-Za-z0-9_-]+ -> tokOff/tokLen, eax 1/0
F1PamWord:
    call F1SkipWS
    mov rax,[rbp-48]
    mov [rbp-376],rax
.loop:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .end
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'A'
    jb .check2
    cmp eax,'Z'
    jbe .take
    cmp eax,'a'
    jb .check2
    cmp eax,'z'
    jbe .take
.check2:
    cmp eax,'0'
    jb .check3
    cmp eax,'9'
    jbe .take
.check3:
    cmp eax,'_'
    je .take
    cmp eax,'-'
    je .take
    jmp .end
.take:
    inc qword [rbp-48]
    jmp .loop
.end:
    mov rax,[rbp-48]
    sub rax,[rbp-376]
    mov [rbp-384],rax
    test rax,rax
    jz .fail
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; F1TokEqCI(rcx=aiguille, rdx=longueur) -> eax 1 si tokOff/tokLen egale
; (insensible a la casse pour les lettres)
F1TokEqCI:
    cmp rdx,[rbp-384]
    jne .no
    xor r8d,r8d
.loop:
    cmp r8,rdx
    jae .yes
    mov r9,[rbp-8]
    add r9,[rbp-376]
    movzx eax,byte [r9+r8]
    cmp eax,'A'
    jb .cmp
    cmp eax,'Z'
    ja .cmp
    add eax,32
.cmp:
    movzx r10d,byte [rcx+r8]
    cmp r10d,'A'
    jb .cmp2
    cmp r10d,'Z'
    ja .cmp2
    add r10d,32
.cmp2:
    cmp eax,r10d
    jne .no
    inc r8
    jmp .loop
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; F1FindSub(rcx=debut, rdx=aiguille, r8=longueur, r9=limite) -> rax
; position ou -1 (debuts cherches < limite, match dans le fichier)
F1FindSub:
    mov [rbp-400],rcx             ; i
    mov [rbp-408],rdx
    mov [rbp-416],r8
    mov [rbp-424],r9
.outer:
    mov rax,[rbp-400]
    cmp rax,[rbp-424]
    jae .notfound
    add rax,[rbp-416]
    cmp rax,[rbp-16]
    ja .notfound
    xor r8d,r8d                   ; j
.inner:
    cmp r8,[rbp-416]
    jae .found
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    movzx eax,byte [rcx+r8]
    mov rcx,[rbp-408]
    movzx edx,byte [rcx+r8]
    cmp eax,edx
    jne .next
    inc r8
    jmp .inner
.next:
    inc qword [rbp-400]
    jmp .outer
.found:
    mov rax,[rbp-400]
    ret
.notfound:
    mov rax,-1
    ret

; F1FindByte(rcx=debut, rdx=octet, r8=limite) -> rax position ou -1
F1FindByte:
.loop:
    cmp rcx,r8
    jae .notfound
    cmp rcx,[rbp-16]
    jae .notfound
    mov rax,[rbp-8]
    movzx eax,byte [rax+rcx]
    cmp eax,edx
    je .found
    inc rcx
    jmp .loop
.found:
    mov rax,rcx
    ret
.notfound:
    mov rax,-1
    ret

; F1NextQuoted : prochaine chaine C "..." (commentaires /* */ et //
; hors chaines ignores) -> strPos/strEnd, pos apres, eax 1/0
F1NextQuoted:
.scan:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'"'
    je .string
    cmp eax,'/'
    jne .advance
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbp-16]
    jae .advance
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'*'
    je .blockcomment
    cmp eax,'/'
    je .linecomment
.advance:
    inc qword [rbp-48]
    jmp .scan
.blockcomment:
    add qword [rbp-48],2
.bcloop:
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    cmp byte [rcx+rax-1],'*'
    jne .bcnext
    cmp byte [rcx+rax],'/'
    je .bcdone
.bcnext:
    inc qword [rbp-48]
    jmp .bcloop
.bcdone:
    add qword [rbp-48],2
    jmp .scan
.linecomment:
    add qword [rbp-48],2
.lcloop:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    cmp eax,10
    jne .lcloop
    jmp .scan
.string:
    mov rax,[rbp-48]
    inc rax
    mov [rbp-232],rax             ; strPos
    mov [rbp-400],rax             ; q
.qloop:
    mov rax,[rbp-400]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'"'
    je .qdone
    cmp eax,'\'
    je .qescape
    inc qword [rbp-400]
    jmp .qloop
.qescape:
    add qword [rbp-400],2
    jmp .qloop
.qdone:
    mov rax,[rbp-400]
    mov [rbp-240],rax             ; strEnd
    inc rax
    mov [rbp-48],rax              ; pos apres le guillemet fermant
    mov eax,1
    ret
.fail:
    xor eax,eax
    ret

; F1StrChar : caractere decode de la chaine courante -> rax ou -1
F1StrChar:
    mov rax,[rbp-232]
    cmp rax,[rbp-240]
    jae .end
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-232]
    cmp eax,'\'
    jne .done
    mov rcx,[rbp-232]
    cmp rcx,[rbp-240]
    jae .done                     ; backslash final litteral
    mov rdx,[rbp-8]
    movzx eax,byte [rdx+rcx]
    inc qword [rbp-232]
    cmp eax,'n'
    je .nl
    cmp eax,'t'
    je .tab
    cmp eax,'r'
    je .cr
    cmp eax,'0'
    je .zero
.done:
    ret
.nl:
    mov eax,10
    ret
.tab:
    mov eax,9
    ret
.cr:
    mov eax,13
    ret
.zero:
    xor eax,eax
    ret
.end:
    mov rax,-1
    ret

; F1Scale(rax=valeur, rcx=max) -> rax 0..255 arrondi, valeur bornee
F1Scale:
    test rcx,rcx
    jz .zero
    cmp rax,rcx
    jbe .clamped
    mov rax,rcx
.clamped:
    cmp rcx,255
    je .done
    cmp rcx,1
    je .one
    imul rax,255
    mov rdx,rcx
    shr rdx,1
    add rax,rdx
    xor edx,edx
    div rcx
.done:
    ret
.one:
    imul rax,255
    ret
.zero:
    xor eax,eax
    ret

; F1BE32(rcx=offset) -> rax ; F1BE16 idem (bornes chez l'appelant)
F1BE32:
    mov rdx,[rbp-8]
    add rdx,rcx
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
    ret
F1BE16:
    mov rdx,[rbp-8]
    add rdx,rcx
    movzx eax,byte [rdx]
    shl eax,8
    movzx ecx,byte [rdx+1]
    or eax,ecx
    ret

; F1MapSamples : s0..s3 ([rbp-280..]), mapcode [rbp-312] -> edx BGRA
F1MapSamples:
    cmp qword [rbp-312],2
    je .rgb
    cmp qword [rbp-312],3
    je .rgba
    mov rax,[rbp-280]             ; gris / BW
    mov rdx,rax
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-280]
    shl rdx,16
    or rax,rdx
    cmp qword [rbp-312],1
    je .graya
    or eax,0xFF000000
    mov edx,eax
    ret
.graya:
    mov rdx,[rbp-288]
    shl rdx,24
    or rax,rdx
    mov edx,eax
    ret
.rgb:
    mov rax,[rbp-296]             ; B
    mov rdx,[rbp-288]
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-280]
    shl rdx,16
    or rax,rdx
    or eax,0xFF000000
    mov edx,eax
    ret
.rgba:
    mov rax,[rbp-296]
    mov rdx,[rbp-288]
    shl rdx,8
    or rax,rdx
    mov rdx,[rbp-280]
    shl rdx,16
    or rax,rdx
    mov rdx,[rbp-304]
    shl rdx,24
    or rax,rdx
    mov edx,eax
    ret

; F1XpmFinalize : candidat courant -> meilleur si priorite superieure
F1XpmFinalize:
    cmp qword [rbp-184],-1
    je .done
    mov rax,[rbp-176]
    cmp rax,[rbp-392]
    jle .done
    mov [rbp-392],rax
    mov rax,[rbp-184]
    mov [rbp-376],rax             ; tokOff
    mov rax,[rbp-312]
    sub rax,[rbp-184]
    mov [rbp-384],rax             ; tokLen
.done:
    ret

; F1HashInsert : cle [rbp-248], couleur [rbp-256] -> eax 1/0
F1HashInsert:
    mov eax,[rbp-248]
    imul eax,0x9E3779B1
    mov ecx,[rbp-200]
    shr eax,cl
    mov [rbp-400],rax             ; index
    mov qword [rbp-408],0         ; sondes
.loop:
    mov rax,[rbp-24]
    mov rcx,[rax+INF_WORKPTR]
    mov rax,[rbp-400]
    shl rax,4
    add rcx,rax                   ; entree
    cmp dword [rcx+8],0
    je .store
    mov eax,[rbp-248]
    cmp [rcx],eax
    je .store
    mov rax,[rbp-400]
    inc rax
    and rax,[rbp-104]
    mov [rbp-400],rax
    inc qword [rbp-408]
    mov rax,[rbp-408]
    cmp rax,[rbp-96]
    jb .loop
    xor eax,eax
    ret
.store:
    mov eax,[rbp-248]
    mov [rcx],eax
    mov eax,[rbp-256]
    mov [rcx+4],eax
    mov dword [rcx+8],1
    mov eax,1
    ret

; F1HashLookup : cle [rbp-248] -> rax couleur, rdx 1 trouve / 0
F1HashLookup:
    mov eax,[rbp-248]
    imul eax,0x9E3779B1
    mov ecx,[rbp-200]
    shr eax,cl
    mov [rbp-400],rax
    mov qword [rbp-408],0
.loop:
    mov rax,[rbp-24]
    mov rcx,[rax+INF_WORKPTR]
    mov rax,[rbp-400]
    shl rax,4
    add rcx,rax
    cmp dword [rcx+8],0
    je .notfound
    mov eax,[rbp-248]
    cmp [rcx],eax
    je .found
    mov rax,[rbp-400]
    inc rax
    and rax,[rbp-104]
    mov [rbp-400],rax
    inc qword [rbp-408]
    mov rax,[rbp-408]
    cmp rax,[rbp-96]
    jb .loop
.notfound:
    xor eax,eax
    xor edx,edx
    ret
.found:
    mov eax,[rcx+4]
    mov edx,1
    ret

; F1RasByte -> rax octet ou -1 (etat p5..p8)
F1RasByte:
    cmp qword [rbp-136],0
    je .raw
    cmp qword [rbp-120],0
    je .token
    dec qword [rbp-120]
    mov rax,[rbp-128]
    ret
.token:
    mov rax,[rbp-112]
    cmp rax,[rbp-16]
    jae .eof
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-112]
    cmp eax,0x80
    jne .done
    mov rax,[rbp-112]
    cmp rax,[rbp-16]
    jae .eof
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-112]
    test eax,eax
    jz .literal80
    mov [rbp-120],rax             ; repetitions restantes apres celle-ci
    mov rax,[rbp-112]
    cmp rax,[rbp-16]
    jae .eof
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-112]
    mov [rbp-128],rax
.done:
    ret
.literal80:
    mov eax,0x80
    ret
.raw:
    mov rax,[rbp-112]
    cmp rax,[rbp-16]
    jae .eof
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-112]
    ret
.eof:
    mov rax,-1
    ret

; F1SgiStore : valeur [rbp-176], canal [rbp-200], canaux [rbp-96]
F1SgiStore:
    mov rax,[rbp-152]
    imul rax,[rbp-32]
    add rax,[rbp-144]
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_OUTPTR]
    lea rcx,[rcx+rax*4]
    cmp qword [rbp-200],0
    jne .channel
    cmp qword [rbp-96],2
    ja .red
    mov rax,[rbp-176]             ; gris : B=G=R
    mov [rcx],al
    mov [rcx+1],al
    mov [rcx+2],al
    ret
.red:
    mov rax,[rbp-176]
    mov [rcx+2],al
    ret
.channel:
    cmp qword [rbp-96],2
    je .alpha                     ; gris+alpha
    cmp qword [rbp-200],1
    je .green
    cmp qword [rbp-200],2
    je .blue
.alpha:
    mov rax,[rbp-176]
    mov [rcx+3],al
    ret
.green:
    mov rax,[rbp-176]
    mov [rcx+1],al
    ret
.blue:
    mov rax,[rbp-176]
    mov [rcx],al
    ret

; F1Varint -> rax valeur, rdx 1/0 (WBMP, 5 octets max)
F1Varint:
    mov qword [rbp-400],0         ; valeur
    mov qword [rbp-408],0         ; octets
.loop:
    cmp qword [rbp-408],5
    jae .fail
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    inc qword [rbp-408]
    mov rdx,[rbp-400]
    shl rdx,7
    mov ecx,eax
    and ecx,0x7F
    or rdx,rcx
    mov [rbp-400],rdx
    cmp rdx,268435455
    ja .fail
    test eax,0x80
    jnz .loop
    mov rax,[rbp-400]
    mov edx,1
    ret
.fail:
    xor eax,eax
    xor edx,edx
    ret

; F1ParseCNum -> rax valeur, rdx 1/0 (XBM : separateurs, commentaires
; C, 0x hex ou decimal ; '}' ou EOF = echec)
F1ParseCNum:
.skip:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,' '
    je .skip1
    cmp eax,9
    je .skip1
    cmp eax,10
    je .skip1
    cmp eax,13
    je .skip1
    cmp eax,','
    je .skip1
    cmp eax,'/'
    je .comment
    jmp .number
.skip1:
    inc qword [rbp-48]
    jmp .skip
.comment:
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'*'
    je .block
    cmp eax,'/'
    je .line
    jmp .fail
.block:
    add qword [rbp-48],2
.bloop:
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    cmp byte [rcx+rax-1],'*'
    jne .bnext
    cmp byte [rcx+rax],'/'
    je .bdone
.bnext:
    inc qword [rbp-48]
    jmp .bloop
.bdone:
    add qword [rbp-48],2
    jmp .skip
.line:
    add qword [rbp-48],2
.lloop:
    mov rax,[rbp-48]
    cmp rax,[rbp-16]
    jae .fail
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-48]
    cmp eax,10
    jne .lloop
    jmp .skip
.number:
    cmp eax,'}'
    je .fail
    cmp eax,'0'
    jne .decimal
    mov rax,[rbp-48]
    inc rax
    cmp rax,[rbp-16]
    jae .decimal
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'x'
    je .hex
    cmp eax,'X'
    je .hex
    jmp .decimal
.hex:
    add qword [rbp-48],2
    xor eax,eax
    xor r8d,r8d
.hloop:
    mov rcx,[rbp-48]
    cmp rcx,[rbp-16]
    jae .hend
    mov rdx,[rbp-8]
    movzx edx,byte [rdx+rcx]
    cmp edx,'0'
    jb .hend
    cmp edx,'9'
    jbe .hdigit
    cmp edx,'a'
    jb .hupper
    cmp edx,'f'
    ja .hend
    sub edx,'a'-10
    jmp .htake
.hupper:
    cmp edx,'A'
    jb .hend
    cmp edx,'F'
    ja .hend
    sub edx,'A'-10
    jmp .htake
.hdigit:
    sub edx,'0'
.htake:
    cmp rax,0x0FFFFFFF
    ja .fail
    shl rax,4
    or rax,rdx
    inc qword [rbp-48]
    inc r8
    jmp .hloop
.hend:
    test r8,r8
    jz .fail
    mov edx,1
    ret
.decimal:
    xor eax,eax
    xor r8d,r8d
.dloop:
    mov rcx,[rbp-48]
    cmp rcx,[rbp-16]
    jae .dend
    mov rdx,[rbp-8]
    movzx edx,byte [rdx+rcx]
    cmp edx,'0'
    jb .dend
    cmp edx,'9'
    ja .dend
    cmp rax,429496729
    ja .fail
    imul rax,10
    lea rax,[rax+rdx-48]
    inc qword [rbp-48]
    inc r8
    jmp .dloop
.dend:
    test r8,r8
    jz .fail
    mov edx,1
    ret
.fail:
    xor eax,eax
    xor edx,edx
    ret

; F1MaskInfo(rcx=masque) -> rax shift, rdx bits (0 si non contigu),
; r8 max du champ
F1MaskInfo:
    test rcx,rcx
    jz .zero
    mov [rbp-400],rcx             ; masque
    bsf rax,rcx
    mov [rbp-408],rax             ; shift
    popcnt rdx,rcx
    mov [rbp-416],rdx             ; bits
    cmp rdx,32
    je .full
    mov r8,1
    mov ecx,edx
    shl r8,cl
    dec r8
    jmp .check
.full:
    mov r8,0xFFFFFFFF
.check:
    mov rax,[rbp-400]
    mov rcx,[rbp-408]
    shr rax,cl
    cmp rax,r8
    jne .noncontig
    mov rax,[rbp-408]
    mov rdx,[rbp-416]
    ret
.noncontig:
    xor eax,eax
    xor edx,edx
    xor r8d,r8d
    ret
.zero:
    xor eax,eax
    xor edx,edx
    xor r8d,r8d
    ret

; F1XwdBit : rowOff [rbp-264], bitPos [rbp-376] -> rax bit
; (lecture bornee a len par securite, 0 hors fichier)
F1XwdBit:
    mov rax,[rbp-376]
    xor edx,edx
    div qword [rbp-120]           ; rax=unite, rdx=bit dans unite
    mov [rbp-400],rdx             ; bitInUnit
    mov rcx,[rbp-120]
    shr rcx,3                     ; octets/unite
    imul rax,rcx
    add rax,[rbp-264]
    mov [rbp-408],rax             ; byteBase
    mov qword [rbp-416],0         ; valeur unite
    mov qword [rbp-424],0         ; i
.loop:
    mov rax,[rbp-120]
    shr rax,3
    cmp [rbp-424],rax
    jae .shift
    mov rax,[rbp-408]
    add rax,[rbp-424]
    cmp rax,[rbp-16]
    jae .byte0
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    jmp .bytehave
.byte0:
    xor eax,eax
.bytehave:
    cmp qword [rbp-112],1
    je .msb
    mov rcx,[rbp-424]
    shl rcx,3
    shl rax,cl
    or [rbp-416],rax
    jmp .next
.msb:
    mov rdx,[rbp-416]
    shl rdx,8
    or rdx,rax
    mov [rbp-416],rdx
.next:
    inc qword [rbp-424]
    jmp .loop
.shift:
    cmp qword [rbp-128],1
    je .msbfirst
    mov rcx,[rbp-400]
    jmp .extract
.msbfirst:
    mov rcx,[rbp-120]
    dec rcx
    sub rcx,[rbp-400]
.extract:
    mov rax,[rbp-416]
    shr rax,cl
    and eax,1
    ret

; F1ColorValue : tokOff/tokLen -> rax BGRA ou -1
; (#hex 3/6/9/12, None/transparent, grayN/greyN, noms X11 ci-dessous)
F1ColorValue:
    mov rax,[rbp-376]
    mov [rbp-400],rax             ; off
    mov rax,[rbp-384]
    mov [rbp-408],rax             ; len
.triml:
    cmp qword [rbp-408],0
    je .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    movzx eax,byte [rcx]
    cmp eax,' '
    je .triml1
    cmp eax,9
    jne .trimr
.triml1:
    inc qword [rbp-400]
    dec qword [rbp-408]
    jmp .triml
.trimr:
    cmp qword [rbp-408],0
    je .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    add rcx,[rbp-408]
    movzx eax,byte [rcx-1]
    cmp eax,' '
    je .trimr1
    cmp eax,9
    jne .trimmed
.trimr1:
    dec qword [rbp-408]
    jmp .trimr
.trimmed:
    mov rax,[rbp-400]
    mov [rbp-376],rax
    mov rax,[rbp-408]
    mov [rbp-384],rax
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    cmp byte [rcx],'#'
    je .hex
    lea rcx,[F1StrNone]
    mov edx,4
    call F1TokEqCI
    test eax,eax
    jnz .transparent
    lea rcx,[F1StrTransparent]
    mov edx,11
    call F1TokEqCI
    test eax,eax
    jnz .transparent
    ; grayN / greyN ?
    cmp qword [rbp-408],5
    jb .names
    mov qword [rbp-416],0         ; i
    lea rcx,[F1StrGrayPre]        ; "gray" (a/e accepte en position 2)
.grapre:
    cmp qword [rbp-416],4
    jae .graynum
    mov rax,[rbp-8]
    add rax,[rbp-400]
    add rax,[rbp-416]
    movzx eax,byte [rax]
    cmp eax,'A'
    jb .grapre2
    cmp eax,'Z'
    ja .grapre2
    add eax,32
.grapre2:
    cmp qword [rbp-416],2
    jne .grapre3
    cmp eax,'e'
    je .grapreok
.grapre3:
    mov rdx,[rbp-416]
    movzx edx,byte [rcx+rdx]
    cmp eax,edx
    jne .names
.grapreok:
    inc qword [rbp-416]
    jmp .grapre
.graynum:
    mov qword [rbp-440],0         ; N
.graynumloop:
    mov rax,[rbp-416]
    cmp rax,[rbp-408]
    jae .graydone
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    add rcx,rax
    movzx eax,byte [rcx]
    cmp eax,'0'
    jb .names
    cmp eax,'9'
    ja .names
    mov rdx,[rbp-440]
    imul rdx,10
    lea rdx,[rdx+rax-48]
    mov [rbp-440],rdx
    cmp rdx,100
    ja .fail
    inc qword [rbp-416]
    jmp .graynumloop
.graydone:
    mov rax,[rbp-440]
    imul rax,255
    add rax,50
    xor edx,edx
    mov ecx,100
    div rcx                       ; v = (N*255+50)/100
    mov rdx,rax
    shl rdx,8
    or rax,rdx
    mov rdx,rax
    and rdx,0xFF
    shl rdx,16
    or rax,rdx
    or eax,0xFF000000
    ret
.transparent:
    xor eax,eax
    ret
.hex:
    mov rax,[rbp-408]
    dec rax                       ; chiffres hex
    cmp rax,3
    je .hexok
    cmp rax,6
    je .hexok
    cmp rax,9
    je .hexok
    cmp rax,12
    jne .fail
.hexok:
    xor edx,edx
    mov ecx,3
    div rcx
    mov [rbp-448],rax             ; chiffres/composante
    mov ecx,eax
    shl ecx,2                     ; bits/composante
    mov eax,1
    shl rax,cl
    dec rax
    mov [rbp-456],rax             ; max
    mov qword [rbp-464],0         ; resultat
    mov qword [rbp-472],0         ; composante 0=R 1=G 2=B
.hexcomp:
    cmp qword [rbp-472],3
    jae .hexdone
    mov qword [rbp-440],0         ; valeur
    mov qword [rbp-480],0         ; k
.hexdigit:
    mov rax,[rbp-480]
    cmp rax,[rbp-448]
    jae .hexscale
    mov rax,[rbp-472]
    imul rax,[rbp-448]
    add rax,[rbp-480]
    add rax,[rbp-400]
    inc rax
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    cmp eax,'0'
    jb .fail
    cmp eax,'9'
    jbe .hexd0
    cmp eax,'a'
    jb .hexupper
    cmp eax,'f'
    ja .fail
    sub eax,'a'-10
    jmp .hextake
.hexupper:
    cmp eax,'A'
    jb .fail
    cmp eax,'F'
    ja .fail
    sub eax,'A'-10
    jmp .hextake
.hexd0:
    sub eax,'0'
.hextake:
    mov rdx,[rbp-440]
    shl rdx,4
    or rdx,rax
    mov [rbp-440],rdx
    inc qword [rbp-480]
    jmp .hexdigit
.hexscale:
    mov rax,[rbp-440]
    mov rcx,[rbp-456]
    call F1Scale
    mov rcx,2
    sub rcx,[rbp-472]
    shl rcx,3                     ; decalage 16/8/0
    shl rax,cl
    or [rbp-464],rax
    inc qword [rbp-472]
    jmp .hexcomp
.hexdone:
    mov rax,[rbp-464]
    or eax,0xFF000000
    ret
.names:
    lea rax,[F1ColorNames]
    mov [rbp-432],rax             ; entree courante
.nameloop:
    mov rcx,[rbp-432]
    cmp byte [rcx],0
    je .fail
    mov qword [rbp-416],0         ; i jeton
    mov qword [rbp-424],0         ; j nom
.namecmp:
    ; sauter separateurs du jeton
    mov rax,[rbp-416]
    cmp rax,[rbp-408]
    jae .nameendtok
    mov rcx,[rbp-8]
    add rcx,[rbp-400]
    add rcx,rax
    movzx eax,byte [rcx]
    cmp eax,' '
    je .nameskip
    cmp eax,9
    je .nameskip
    cmp eax,'-'
    je .nameskip
    cmp eax,'_'
    je .nameskip
    jmp .namechar
.nameskip:
    inc qword [rbp-416]
    jmp .namecmp
.nameendtok:
    mov rcx,[rbp-432]
    add rcx,[rbp-424]
    cmp byte [rcx],0
    je .namematch
    jmp .namenext
.namechar:
    cmp eax,'A'
    jb .namechar2
    cmp eax,'Z'
    ja .namechar2
    add eax,32
.namechar2:
    mov rcx,[rbp-432]
    add rcx,[rbp-424]
    movzx edx,byte [rcx]
    test edx,edx
    jz .namenext                  ; nom fini, jeton continue
    cmp eax,edx
    jne .namenext
    inc qword [rbp-416]
    inc qword [rbp-424]
    jmp .namecmp
.namematch:
    mov rcx,[rbp-432]
    add rcx,[rbp-424]             ; pointe le 0 terminal
    movzx eax,byte [rcx+1]        ; B
    movzx edx,byte [rcx+2]        ; G
    shl edx,8
    or eax,edx
    movzx edx,byte [rcx+3]        ; R
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    ret
.namenext:
    mov rcx,[rbp-432]
.namenextscan:
    cmp byte [rcx],0
    je .namenextdone
    inc rcx
    jmp .namenextscan
.namenextdone:
    lea rax,[rcx+4]               ; 0 + B + G + R
    mov [rbp-432],rax
    jmp .nameloop
.fail:
    mov rax,-1
    ret

section .data
F1StrXpm        db "/* XPM */"
F1StrDefine     db "#define"
F1StrWidth      db "_width"
F1StrHeight     db "_height"
F1StrBits       db "_bits"
F1StrStatic     db "static"
F1StrEndhdr     db "ENDHDR"
F1StrWidthK     db "WIDTH"
F1StrHeightK    db "HEIGHT"
F1StrDepthK     db "DEPTH"
F1StrMaxvalK    db "MAXVAL"
F1StrTuplK      db "TUPLTYPE"
F1StrBw         db "BLACKANDWHITE"
F1StrBwa        db "BLACKANDWHITE_ALPHA"
F1StrGray       db "GRAYSCALE"
F1StrGraya      db "GRAYSCALE_ALPHA"
F1StrRgb        db "RGB"
F1StrRgba       db "RGB_ALPHA"
F1StrAlpha      db "ALPHA"
F1StrNone       db "None"
F1StrTransparent db "transparent"
F1StrGrayPre    db "gray"
; Noms de couleurs X11 (rgb.txt, sous-ensemble) + CSS de base :
; entree = nom minuscule, 0, B, G, R ; termine par un octet 0.
F1ColorNames:
    db "aliceblue",0,255,248,240
    db "antiquewhite",0,215,235,250
    db "aqua",0,255,255,0
    db "aquamarine",0,212,255,127
    db "azure",0,255,255,240
    db "beige",0,220,245,245
    db "bisque",0,196,228,255
    db "black",0,0,0,0
    db "blanchedalmond",0,205,235,255
    db "blue",0,255,0,0
    db "blueviolet",0,226,43,138
    db "brown",0,42,42,165
    db "burlywood",0,135,184,222
    db "cadetblue",0,160,158,95
    db "chartreuse",0,0,255,127
    db "chocolate",0,30,105,210
    db "coral",0,80,127,255
    db "cornflowerblue",0,237,149,100
    db "cornsilk",0,220,248,255
    db "crimson",0,60,20,220
    db "cyan",0,255,255,0
    db "darkblue",0,139,0,0
    db "darkcyan",0,139,139,0
    db "darkgoldenrod",0,11,134,184
    db "darkgray",0,169,169,169
    db "darkgrey",0,169,169,169
    db "darkgreen",0,0,100,0
    db "darkkhaki",0,107,183,189
    db "darkmagenta",0,139,0,139
    db "darkolivegreen",0,47,107,85
    db "darkorange",0,0,140,255
    db "darkorchid",0,204,50,153
    db "darkred",0,0,0,139
    db "darksalmon",0,122,150,233
    db "darkseagreen",0,143,188,143
    db "darkslateblue",0,139,61,72
    db "darkslategray",0,79,79,47
    db "darkslategrey",0,79,79,47
    db "darkturquoise",0,209,206,0
    db "darkviolet",0,211,0,148
    db "deeppink",0,147,20,255
    db "deepskyblue",0,255,191,0
    db "dimgray",0,105,105,105
    db "dimgrey",0,105,105,105
    db "dodgerblue",0,255,144,30
    db "firebrick",0,34,34,178
    db "floralwhite",0,240,250,255
    db "forestgreen",0,34,139,34
    db "fuchsia",0,255,0,255
    db "gainsboro",0,220,220,220
    db "ghostwhite",0,255,248,248
    db "gold",0,0,215,255
    db "goldenrod",0,32,165,218
    db "gray",0,190,190,190
    db "grey",0,190,190,190
    db "green",0,0,255,0
    db "greenyellow",0,47,255,173
    db "honeydew",0,240,255,240
    db "hotpink",0,180,105,255
    db "indianred",0,92,92,205
    db "indigo",0,130,0,75
    db "ivory",0,240,255,255
    db "khaki",0,140,230,240
    db "lavender",0,250,230,230
    db "lavenderblush",0,245,240,255
    db "lawngreen",0,0,252,124
    db "lemonchiffon",0,205,250,255
    db "lightblue",0,230,216,173
    db "lightcoral",0,128,128,240
    db "lightcyan",0,255,255,224
    db "lightgoldenrodyellow",0,210,250,250
    db "lightgray",0,211,211,211
    db "lightgrey",0,211,211,211
    db "lightgreen",0,144,238,144
    db "lightpink",0,193,182,255
    db "lightsalmon",0,122,160,255
    db "lightseagreen",0,170,178,32
    db "lightskyblue",0,250,206,135
    db "lightslategray",0,153,136,119
    db "lightslategrey",0,153,136,119
    db "lightsteelblue",0,222,196,176
    db "lightyellow",0,224,255,255
    db "lime",0,0,255,0
    db "limegreen",0,50,205,50
    db "linen",0,230,240,250
    db "magenta",0,255,0,255
    db "maroon",0,96,48,176
    db "mediumaquamarine",0,170,205,102
    db "mediumblue",0,205,0,0
    db "mediumorchid",0,211,85,186
    db "mediumpurple",0,219,112,147
    db "mediumseagreen",0,113,179,60
    db "mediumslateblue",0,238,104,123
    db "mediumspringgreen",0,154,250,0
    db "mediumturquoise",0,204,209,72
    db "mediumvioletred",0,133,21,199
    db "midnightblue",0,112,25,25
    db "mintcream",0,250,255,245
    db "mistyrose",0,225,228,255
    db "moccasin",0,181,228,255
    db "navajowhite",0,173,222,255
    db "navy",0,128,0,0
    db "oldlace",0,230,245,253
    db "olive",0,0,128,128
    db "olivedrab",0,35,142,107
    db "orange",0,0,165,255
    db "orangered",0,0,69,255
    db "orchid",0,214,112,218
    db "palegoldenrod",0,170,232,238
    db "palegreen",0,152,251,152
    db "paleturquoise",0,238,238,175
    db "palevioletred",0,147,112,219
    db "papayawhip",0,213,239,255
    db "peachpuff",0,185,218,255
    db "peru",0,63,133,205
    db "pink",0,203,192,255
    db "plum",0,221,160,221
    db "powderblue",0,230,224,176
    db "purple",0,240,32,160
    db "red",0,0,0,255
    db "rosybrown",0,143,143,188
    db "royalblue",0,225,105,65
    db "saddlebrown",0,19,69,139
    db "salmon",0,114,128,250
    db "sandybrown",0,96,164,244
    db "seagreen",0,87,139,46
    db "seashell",0,238,245,255
    db "sienna",0,45,82,160
    db "silver",0,192,192,192
    db "skyblue",0,235,206,135
    db "slateblue",0,205,90,106
    db "slategray",0,144,128,112
    db "slategrey",0,144,128,112
    db "snow",0,250,250,255
    db "springgreen",0,127,255,0
    db "steelblue",0,180,130,70
    db "tan",0,140,180,210
    db "teal",0,128,128,0
    db "thistle",0,216,191,216
    db "tomato",0,71,99,255
    db "turquoise",0,208,224,64
    db "violet",0,238,130,238
    db "wheat",0,179,222,245
    db "white",0,255,255,255
    db "whitesmoke",0,245,245,245
    db "yellow",0,0,255,255
    db "yellowgreen",0,50,205,154
    db 0
section .text
