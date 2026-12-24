; ============================================================================
; dxf.inc - rendu DXF (AutoCAD Drawing Exchange Format) 100% assembleur
; maison, Haswell x86-64, aucune librairie, aucun appel Windows/OS :
; fonction pure memoire -> BGRA, meme ABI que decoders.inc/anieps.inc.
; Inclure APRES decoders.inc (INF_*, BudgetInit/BudgetCharge).
;
;   DecodeDxfNative(rcx=buf, rdx=len, r8d=thumbSize boite max, r9=info)
;   retour eax : 1 ok, 0 echec/placeholder, 2 outCap insuffisant
;                (srcW/H et outW/H poses), 3 workSize insuffisant
;                (workNeeded pose, reessayer depuis le debut)
;   info : srcW/H = outW/H (vectoriel : pas de taille intrinseque en px,
;          comme la sortie SVG ajustee a la boite), INF_FMT='X',
;          INF_SCALE=1, INF_WORKNEED=1605632 (points polyligne
;          65536*24 o + table calques 512*64 o), INF_DIAG0 = entites
;          dessinees, INF_DIAG1 = entites ignorees/non supportees,
;          INF_DETAIL = 40 | contexte<<8, contexte = format<<4 | raison
;          (format 1=ASCII, 2=binaire ; raison 0 ok, 1 pas un DXF/parse,
;          2 aucune entite dessinable visible, 3 bbox invalide).
;          Budget depasse : octet bas 33 (BudgetCharge, contexte garde) ;
;          outCap/workCap : octet bas 16/17, contexte garde.
;   thumbSize <=0 -> 256, <8 -> 8, >1024 -> plafonne a 1024 ;
;   EXACTEMENT dans la boite (grand cote = thumbSize, ratio preserve).
; Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (convention Win64).
; Aucune globale mutable (tables en lecture seule) : thread-safe.
;
; Corpus de Jerome (AUTRET1.DXF, 5034 o) : DXF ASCII CRLF tres ancien
; (aucun $ACADVER, aucun handle 5/330, sections HEADER/TABLES/ENTITIES
; seulement, pas de BLOCKS/OBJECTS), $EXTMIN (-2.1,-1.35),
; $EXTMAX (11.65,12.48894), 10 calques "1".."10" tous couleur 7,
; ENTITIES = 35 LINE + 5 ARC, tous calque "1" couleur 62=7 explicite.
; L'EXTMAX y=12.49 depasse largement le dessin reel (y<=8.5) : le
; cadrage utilise donc la bbox REELLE des entites visibles (EXTMIN/
; EXTMAX lus mais jamais utilises pour cadrer : ils peuvent etre
; perimes), marge 2,5 % du grand cote de chaque cote.
;
; Couvert :
; - DXF ASCII (paires code/valeur ligne a ligne, BOM UTF-8 tolere,
;   commentaires 999, valeurs texte non tronquees a gauche) et DXF
;   binaire (sentinelle "AutoCAD Binary DXF", codes 1 octet ou
;   255+int16, valeurs typees par plage de code selon la spec).
; - Sections HEADER ($EXTMIN/$EXTMAX/$ACADVER), TABLES (LAYER :
;   nom/couleur 62/drapeaux 70), ENTITIES. BLOCKS/OBJECTS ignores
;   (INSERT non expanse : limite assumee, voir ci-dessous).
; - Entites : LINE, CIRCLE, ARC (angles degres, sens CCW, enroulement
;   normalise), POINT (disque), LWPOLYLINE (sommets 10/20, bulge 42,
;   fermeture 70 bit0), POLYLINE/VERTEX/SEQEND (idem, sommets
;   polyface 70 bit7 ignores), TEXT et MTEXT (police maison 3x5
;   majuscules/chiffres/ponctuation, minuscules repliees, hauteur 40,
;   facteur largeur 41, rotation 50 ou direction 11/21 MTEXT,
;   alignements 72/73 TEXT et attache 71 MTEXT approches, codes
;   MTEXT \P \~ \{ \} \f...; \H...; etc. et %%d/%%p/%%c/%%% depouilles,
;   pas de retour a la ligne automatique MTEXT).
; - Couleurs : fond BLANC opaque (choix vignette : les plans sont
;   lisibles sur fond clair, ACI 7 = noir comme AutoCAD sur fond
;   blanc), ACI 1-9 exactes, 250-255 gris exacts, 10-249 approximees
;   par la roue HSV 24 teintes x 10 nuances (V/S de la table ACI),
;   256 BYLAYER via la table LAYER, 0 BYBLOCK -> 7, true color 420,
;   calque gele (70 bit0) ou eteint (couleur <0) -> entite sautee,
;   invisible 60=1 et espace papier 67=1 sautes.
; - Rendu : segments 1 px anti-aliases Xiaolin Wu (2 pixels par pas
;   sur l'axe majeur, couverture source-over), cercles/arcs/bulges
;   echantillonnes (pas <=2 px, plafonds), clipping Liang-Barsky,
;   epaisseurs (370/43/largeurs sommet), types de ligne, remplissages
;   et extrusion OCS (210/220/230, plan XY suppose) ignores.
; - Deux passes sur le fichier (bbox puis dessin), aucun stockage
;   d'entites : seuls les points de la polyligne courante (plafond
;   65536, excedent compte en ignore) et la table des calques
;   (plafond 512) vivent dans work.
; Limites / non supporte (entite ignoree et comptee INF_DIAG1, jamais
; d'echec si le reste se dessine) : INSERT/BLOCK (pas d'expansion),
; DIMENSION, HATCH, SPLINE, ELLIPSE, SOLID/TRACE/3DFACE, IMAGE,
; LEADER, ATTRIB/ATTDEF, VIEWPORT, entites 3D reelles. Fichier
; <= 64 Mio conseille (budget dur de toute facon), coordonnees
; |x|,|y| <= 1e12, rayon > 0. Troncature en cours d'entite : la
; partie lisible est dessinee (tolerance vignette) si au moins une
; entite complete/visible existe, sinon retour 0 raison 2.
; Budget dur : BudgetCharge par 256 paires, par segment (pas/2+32),
; par caractere de texte ; depassement = retour 0 detail 33.
; ============================================================================
%ifndef DXF_INC_INCLUDED
%define DXF_INC_INCLUDED

%define DXF_WORKNEED 1605632
%define DXF_PTS_OFF 0
%define DXF_PTS_MAX 65536
%define DXF_LAY_OFF 1572864
%define DXF_LAY_MAX 512
; types d'entite (ctx DX_ENT)
%define DXE_NONE 0
%define DXE_LINE 1
%define DXE_CIRCLE 2
%define DXE_ARC 3
%define DXE_POINT 4
%define DXE_LWPOLY 5
%define DXE_POLY 6
%define DXE_VERTEX 7
%define DXE_TEXT 8
%define DXE_MTEXT 9
%define DXE_LAYER 10
%define DXE_SEQEND 11
%define DXE_UNKNOWN 12
; sections (ctx DX_SEC)
%define DXS_NONE 0
%define DXS_HEADER 1
%define DXS_TABLES 2
%define DXS_BLOCKS 3
%define DXS_ENTITIES 4
%define DXS_EXPECT 5
%define DXS_OTHER 6
; contexte sur la pile de DecodeDxfNative, pointe par rbx (helpers compris)
%define DX_BUF 0
%define DX_LEN 8
%define DX_POS 16
%define DX_INFO 24
%define DX_THUMB 32
%define DX_PASS 40
%define DX_SEC 48
%define DX_CODE 56
%define DX_VPTR 64
%define DX_VLEN 72
%define DX_VINT 80
%define DX_VDBL 88
%define DX_PAIRS 96
%define DX_BINARY 104
%define DX_BUDGETERR 112
%define DX_PARSEERR 120
%define DX_SAWSEC 128
%define DX_HASWORK 136
%define DX_EXTMINX 144
%define DX_EXTMINY 152
%define DX_EXTMAXX 160
%define DX_EXTMAXY 168
%define DX_HASEXT 176
%define DX_BBMINX 184
%define DX_BBMINY 192
%define DX_BBMAXX 200
%define DX_BBMAXY 208
%define DX_HASBB 216
%define DX_DRAWN 224
%define DX_IGNORED 232
%define DX_LAYCOUNT 240
%define DX_ENT 248
%define DX_ECOLOR 256
%define DX_ETRUE 264
%define DX_EFLAGS 272
%define DX_EVIS 280
%define DX_EPAPER 288
%define DX_ELAYPTR 296
%define DX_ELAYLEN 304
%define DX_X1 312
%define DX_Y1 320
%define DX_X2 328
%define DX_Y2 336
%define DX_R 344
%define DX_A1 352
%define DX_A2 360
%define DX_H 368
%define DX_ROT 376
%define DX_WF 384
%define DX_HAS 392
%define DX_HALIGN 400
%define DX_VALIGN 408
%define DX_TWIDTH 416
%define DX_ROTSET 424
%define DX_CHUNKS 432
%define DX_CHUNK0 440
; 440..568 : 8 chunks texte (ptr,len)
%define DX_POLYACT 568
%define DX_POLYCLOSED 576
%define DX_POLYCOLOR 584
%define DX_POLYTRUE 592
%define DX_POLYVIS 600
%define DX_POLYPAPER 608
%define DX_POLYLAYPTR 616
%define DX_POLYLAYLEN 624
%define DX_PTCNT 632
%define DX_PTSTORED 640
%define DX_FIRSTX 648
%define DX_FIRSTY 656
%define DX_PREVX 664
%define DX_PREVY 672
%define DX_PREVBULGE 680
%define DX_PREVVALID 688
%define DX_PENDX 696
%define DX_PENDY 704
%define DX_PENDBULGE 712
%define DX_PENDVALID 720
%define DX_VX 728
%define DX_VY 736
%define DX_VBULGE 744
%define DX_VFLAGS 752
%define DX_LAYNAMEPTR 760
%define DX_LAYNAMELEN 768
%define DX_LAYCOLOR 776
%define DX_LAYFLAGS 784
%define DX_HDRVAR 792
%define DX_OUTW 800
%define DX_OUTH 808
%define DX_SCALE 816
%define DX_MAPOX 824
%define DX_MAPOY 832
%define DX_COLOR 840
%define DX_COLSRC 848
%define DX_ARCCX 856
%define DX_ARCCY 864
%define DX_ARCR 872
%define DX_ARCSTART 880
%define DX_ARCSWEEP 888
%define DX_TXTOFFX 896
%define DX_TXTOFFY 904
%define DX_TXTW 912
%define DX_TXTH 920
%define DX_TMP0 928
%define DX_TMP1 936
%define DX_TMP2 944
%define DX_TMP3 952
%define DX_TMP4 960
%define DX_TMP5 968
%define DX_TMP6 976
%define DX_TMP7 984
%define DX_REASON 992
%define DX_CTXSIZE 1024

section .data
align 8
DxfD0:      dq 0.0
DxfD1:      dq 1.0
DxfD05:     dq 0.5
DxfD2:      dq 2.0
DxfD3:      dq 3.0
DxfD4:      dq 4.0
DxfD5:      dq 5.0
DxfD10:     dq 10.0
DxfD60:     dq 60.0
DxfD255:    dq 255.0
DxfD360:    dq 360.0
DxfPi:      dq 3.141592653589793
DxfTwoPi:   dq 6.283185307179586
DxfDeg2Rad: dq 0.017453292519943295
DxfEps:     dq 1.0e-12
DxfMaxCoord: dq 1.0e12
DxfMargin:  dq 0.025
DxfCharW:   dq 0.72
DxfGlyphW:  dq 0.6
DxfLineH:   dq 1.2
align 16
DxfAbsMask: dq 0x7FFFFFFFFFFFFFFF,0
align 16
DxfSignMask: dq 0x8000000000000000,0
DxfPow10:   dq 1.0e1,1.0e2,1.0e4,1.0e8,1.0e16,1.0e32,1.0e64,1.0e128,1.0e256
; ACI 1-9 en BGRA (7 = noir sur fond blanc), 250-255 gris
DxfAci19:   dd 0xFF0000FF,0xFF00FFFF,0xFF00FF00,0xFFFFFF00,0xFFFF0000
            dd 0xFFFF00FF,0xFF000000,0xFF808080,0xFFC0C0C0
DxfAciGray: dd 0xFF333333,0xFF505050,0xFF696969,0xFF828282,0xFFBFBFBF,0xFFFFFFFF
; nuances ACI 10-249 : V et S par offset dans le groupe de teinte
DxfAciV:    db 255,255,165,165,127,127,76,76,38,38
DxfAciS:    db 255,128,255,128,255,128,255,128,255,128
; police 3x5, bits 14..0 ligne par ligne, ASCII 32..126
DxfFont:
    dw 0x0000,0x2482,0x5A00,0x5F7D,0x3C8E,0x52A5,0x2AAB,0x2400
    dw 0x1491,0x4494,0x5540,0x05D0,0x0014,0x01C0,0x0002,0x12A4
    dw 0x7B6F,0x2C97,0x62A7,0x628E,0x5BC9,0x798E,0x39AA,0x7292
    dw 0x2AAA,0x2ACE,0x0410,0x0414,0x1511,0x0E38,0x4454,0x6282
    dw 0x2BE3,0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B
    dw 0x5BED,0x7497,0x126A,0x5BAD,0x4927,0x5F6D,0x5FFD,0x2B6A
    dw 0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5B7D
    dw 0x5AAD,0x5A92,0x72A7,0x3493,0x4889,0x6496,0x2A00,0x0007
    dw 0x2200,0x2BED,0x6BAE,0x3923,0x6B6E,0x79A7,0x79A4,0x396B
    dw 0x5BED,0x7497,0x126A,0x5BAD,0x4927,0x5F6D,0x5FFD,0x2B6A
    dw 0x6BA4,0x2B73,0x6BAD,0x388E,0x7492,0x5B6F,0x5B6A,0x5B7D
    dw 0x5AAD,0x5A92,0x72A7,0x1591,0x2492,0x44D4,0x0780
DxfStrSection: db "SECTION",0
DxfStrEndsec:  db "ENDSEC",0
DxfStrEof:     db "EOF",0
DxfStrHeader:  db "HEADER",0
DxfStrTables:  db "TABLES",0
DxfStrBlocks:  db "BLOCKS",0
DxfStrEntities: db "ENTITIES",0
DxfStrLine:    db "LINE",0
DxfStrCircle:  db "CIRCLE",0
DxfStrArc:     db "ARC",0
DxfStrPoint:   db "POINT",0
DxfStrLwpoly:  db "LWPOLYLINE",0
DxfStrPoly:    db "POLYLINE",0
DxfStrVertex:  db "VERTEX",0
DxfStrSeqend:  db "SEQEND",0
DxfStrText:    db "TEXT",0
DxfStrMtext:   db "MTEXT",0
DxfStrLayer:   db "LAYER",0
DxfStrExtmin:  db "$EXTMIN",0
DxfStrExtmax:  db "$EXTMAX",0
DxfStrAcadver: db "$ACADVER",0
DxfBinarySig:  db "AutoCAD Binary DXF",13,10,0x1A,0

section .text

; DxfStrEq(rsi=chaine attendue terminee par 0) -> eax 1 si la valeur
; courante (DX_VPTR/DX_VLEN, espaces/tab/CR de bord ignores, casse
; ASCII ignoree) lui est egale. Feuille, ecrase rax,rcx,rdx,rsi,rdi,r8.
DxfStrEq:
    mov rcx,[rbx+DX_VPTR]
    mov rdx,[rbx+DX_VLEN]
    test rcx,rcx
    jz .no
.triml:
    test rdx,rdx
    jz .len
    movzx eax,byte [rcx]
    cmp eax,' '
    je .skipl
    cmp eax,9
    je .skipl
    cmp eax,13
    jne .trimr
.skipl:
    inc rcx
    dec rdx
    jmp .triml
.trimr:
    test rdx,rdx
    jz .len
    movzx eax,byte [rcx+rdx-1]
    cmp eax,' '
    je .skipr
    cmp eax,9
    je .skipr
    cmp eax,13
    jne .len
.skipr:
    dec rdx
    jmp .trimr
.len:
    xor edi,edi
.explen:
    cmp byte [rsi+rdi],0
    je .cmp
    inc rdi
    jmp .explen
.cmp:
    cmp rdi,rdx
    jne .no
    xor r8d,r8d
.loop:
    cmp r8,rdx
    jae .yes
    movzx eax,byte [rcx+r8]
    cmp eax,'a'
    jb .folded
    cmp eax,'z'
    ja .folded
    sub eax,32
.folded:
    cmp al,[rsi+r8]
    jne .no
    inc r8
    jmp .loop
.yes:
    mov eax,1
    ret
.no:
    xor eax,eax
    ret

; DxfParseNum(rsi=ptr, rdx=len) -> xmm0 double, rax int64 sature,
; ecx=1 si syntaxe numerique (signe, chiffres, ., exposant e/E).
; Feuille (pile locale), ecrase rax,rcx,rdx,rsi,rdi,r8,r9,xmm0-2.
DxfParseNum:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rsi
    lea rax,[rsi+rdx]
    mov [rbp-16],rax              ; fin
    mov qword [rbp-24],0          ; signe negatif
    mov qword [rbp-32],0          ; valeur double (bits)
    mov qword [rbp-40],0          ; exposant decimal
    mov qword [rbp-48],0          ; chiffres vus
    mov qword [rbp-56],0          ; entier sature
    xorpd xmm0,xmm0
    movsd [rbp-32],xmm0
.skip:
    cmp rsi,[rbp-16]
    jae .done
    movzx eax,byte [rsi]
    cmp eax,' '
    je .skip1
    cmp eax,9
    je .skip1
    cmp eax,13
    jne .sign
.skip1:
    inc rsi
    jmp .skip
.sign:
    cmp eax,'-'
    je .neg
    cmp eax,'+'
    jne .intdigits
    inc rsi
    jmp .intdigits
.neg:
    mov qword [rbp-24],1
    inc rsi
.intdigits:
    cmp rsi,[rbp-16]
    jae .frac
    movzx eax,byte [rsi]
    sub eax,'0'
    cmp eax,9
    ja .frac
    inc qword [rbp-48]
    cmp qword [rbp-48],18
    ja .intskip
    movsd xmm0,[rbp-32]
    mulsd xmm0,[rel DxfD10]
    cvtsi2sd xmm1,eax
    addsd xmm0,xmm1
    movsd [rbp-32],xmm0
    mov rax,[rbp-56]
    imul rax,10
    movzx edx,byte [rsi]
    lea rax,[rax+rdx-48]
    mov [rbp-56],rax
    jmp .intnext
.intskip:
    inc qword [rbp-40]
.intnext:
    inc rsi
    jmp .intdigits
.frac:
    cmp rsi,[rbp-16]
    jae .exp
    cmp byte [rsi],'.'
    jne .exp
    inc rsi
.fracdigits:
    cmp rsi,[rbp-16]
    jae .exp
    movzx eax,byte [rsi]
    sub eax,'0'
    cmp eax,9
    ja .exp
    inc qword [rbp-48]
    cmp qword [rbp-48],18
    ja .fracnext
    movsd xmm0,[rbp-32]
    mulsd xmm0,[rel DxfD10]
    cvtsi2sd xmm1,eax
    addsd xmm0,xmm1
    movsd [rbp-32],xmm0
    dec qword [rbp-40]
.fracnext:
    inc rsi
    jmp .fracdigits
.exp:
    cmp rsi,[rbp-16]
    jae .done
    movzx eax,byte [rsi]
    cmp eax,'e'
    je .expgo
    cmp eax,'E'
    jne .done
.expgo:
    inc rsi
    xor r8d,r8d                   ; signe exposant
    xor r9d,r9d                   ; valeur exposant
    cmp rsi,[rbp-16]
    jae .expapply
    cmp byte [rsi],'-'
    je .expneg
    cmp byte [rsi],'+'
    jne .expdigits
    inc rsi
    jmp .expdigits
.expneg:
    mov r8d,1
    inc rsi
.expdigits:
    cmp rsi,[rbp-16]
    jae .expapply
    movzx eax,byte [rsi]
    sub eax,'0'
    cmp eax,9
    ja .expapply
    imul r9d,10
    add r9d,eax
    cmp r9d,999
    jbe .expnext
    mov r9d,999
.expnext:
    inc rsi
    jmp .expdigits
.expapply:
    test r8d,r8d
    jz .exppos
    neg r9
.exppos:
    add [rbp-40],r9
.done:
    movsd xmm0,[rbp-32]
    mov rax,[rbp-40]
    cmp rax,400
    jle .expclamp1
    mov rax,400
.expclamp1:
    cmp rax,-400
    jge .expclamp2
    mov rax,-400
.expclamp2:
    test rax,rax
    jz .signapply
    xor ecx,ecx                   ; bit i de |exposant|
    mov rdx,rax
    test rdx,rdx
    jns .powloop
    neg rdx
.powloop:
    cmp ecx,9
    jae .signapply
    test rdx,1
    jz .pownext
    lea rsi,[rel DxfPow10]
    movsd xmm1,[rsi+rcx*8]
    test rax,rax
    js .powdiv
    mulsd xmm0,xmm1
    jmp .pownext
.powdiv:
    divsd xmm0,xmm1
.pownext:
    shr rdx,1
    inc ecx
    jmp .powloop
.signapply:
    cmp qword [rbp-24],0
    je .out
    xorps xmm0,[rel DxfSignMask]
    neg qword [rbp-56]
.out:
    mov rax,[rbp-56]
    xor ecx,ecx
    cmp qword [rbp-48],0
    je .ret
    mov ecx,1
.ret:
    leave
    ret

; DxfNextPair -> eax 1 paire lue (DX_CODE/VPTR/VLEN/VINT/VDBL),
; 0 EOF/tronque/parse (DX_PARSEERR si malforme), -1 budget depasse.
DxfNextPair:
    push rbp
    mov rbp,rsp
    push r12
    push r13
    sub rsp,64
    inc qword [rbx+DX_PAIRS]
    mov rax,[rbx+DX_PAIRS]
    and eax,255
    jnz .nobudget
    mov rcx,[rbx+DX_INFO]
    mov edx,8192
    call BudgetCharge
    test eax,eax
    jnz .nobudget
    mov qword [rbx+DX_BUDGETERR],1
    mov eax,-1
    jmp .ret
.nobudget:
    cmp qword [rbx+DX_BINARY],0
    jne .binary
    ; ---- ASCII : ligne code, ligne valeur
    mov r12,[rbx+DX_POS]
    cmp r12,[rbx+DX_LEN]
    jae .eof
    mov [rbp-32],r12               ; debut ligne code
.scan1:
    cmp r12,[rbx+DX_LEN]
    jae .line1done
    mov rax,[rbx+DX_BUF]
    cmp byte [rax+r12],10
    je .line1done
    inc r12
    jmp .scan1
.line1done:
    mov [rbp-40],r12              ; fin ligne code (avant \n)
    cmp r12,[rbx+DX_LEN]
    jae .pos1
    inc r12
.pos1:
    mov [rbx+DX_POS],r12
    ; parse code : espaces, signe optionnel, chiffres, espaces
    mov rsi,[rbx+DX_BUF]
    add rsi,[rbp-32]
    mov rdx,[rbp-40]
    sub rdx,[rbp-32]
    call DxfParseNum
    test ecx,ecx
    jz .parsefail
    ; verifier que la ligne ne contient que [espace signe chiffres espace]
    mov r12,[rbp-32]
    xor r13d,r13d                 ; chiffres vus
.codecheck:
    cmp r12,[rbp-40]
    jae .codeok
    mov rcx,[rbx+DX_BUF]
    movzx ecx,byte [rcx+r12]
    cmp ecx,' '
    je .ccnext
    cmp ecx,9
    je .ccnext
    cmp ecx,13
    je .ccnext
    cmp ecx,'-'
    je .ccnext
    cmp ecx,'+'
    je .ccnext
    sub ecx,'0'
    cmp ecx,9
    ja .parsefail
    inc r13d
.ccnext:
    inc r12
    jmp .codecheck
.codeok:
    test r13d,r13d
    jz .parsefail
    mov [rbx+DX_CODE],rax
    ; ligne valeur
    mov r12,[rbx+DX_POS]
    cmp r12,[rbx+DX_LEN]
    ja .parsefail
    je .trunc                     ; code sans valeur : tronque
    mov [rbp-48],r12
.scan2:
    cmp r12,[rbx+DX_LEN]
    jae .line2done
    mov rax,[rbx+DX_BUF]
    cmp byte [rax+r12],10
    je .line2done
    inc r12
    jmp .scan2
.line2done:
    mov rax,r12
    sub rax,[rbp-48]
    ; retirer \r final de la longueur
    test rax,rax
    jz .vlen
    mov rcx,[rbx+DX_BUF]
    add rcx,[rbp-48]
    cmp byte [rcx+rax-1],13
    jne .vlen
    dec rax
.vlen:
    mov rcx,[rbx+DX_BUF]
    add rcx,[rbp-48]
    mov [rbx+DX_VPTR],rcx
    mov [rbx+DX_VLEN],rax
    cmp r12,[rbx+DX_LEN]
    jae .pos2
    inc r12
.pos2:
    mov [rbx+DX_POS],r12
    mov rsi,[rbx+DX_VPTR]
    mov rdx,[rbx+DX_VLEN]
    call DxfParseNum
    mov [rbx+DX_VINT],rax
    movsd [rbx+DX_VDBL],xmm0
    mov eax,1
    jmp .ret
.trunc:
    mov qword [rbx+DX_PARSEERR],1
.eof:
    xor eax,eax
    jmp .ret
.parsefail:
    mov qword [rbx+DX_PARSEERR],1
    xor eax,eax
    jmp .ret
    ; ---- binaire
.binary:
    mov r12,[rbx+DX_POS]
    cmp r12,[rbx+DX_LEN]
    jae .eof
    mov rax,[rbx+DX_BUF]
    movzx eax,byte [rax+r12]
    inc r12
    cmp eax,255
    jne .bcode
    lea rax,[r12+2]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    movsx eax,word [rax+r12]
    add r12,2
.bcode:
    mov [rbx+DX_CODE],rax
    mov [rbx+DX_POS],r12
    ; type selon plage de code (spec DXF binaire)
    cmp rax,10
    jb .bstring
    cmp rax,60
    jb .bdouble
    cmp rax,80
    jb .bi16
    cmp rax,90
    jb .bunknown
    cmp rax,100
    jb .bi32
    cmp rax,100
    je .bstring
    cmp rax,102
    je .bstring
    cmp rax,105
    je .bstring
    cmp rax,110
    jb .bunknown
    cmp rax,150
    jb .bdouble
    cmp rax,160
    jb .bunknown
    cmp rax,170
    jb .bi64
    cmp rax,180
    jb .bi16
    cmp rax,210
    jb .bunknown
    cmp rax,240
    jb .bdouble
    cmp rax,270
    jb .bunknown
    cmp rax,280
    jb .bi16
    cmp rax,300
    jb .bi8
    cmp rax,310
    jb .bstring
    cmp rax,320
    jb .bchunk
    cmp rax,370
    jb .bstring
    cmp rax,390
    jb .bi16
    cmp rax,400
    jb .bstring
    cmp rax,410
    jb .bi16
    cmp rax,420
    jb .bstring
    cmp rax,450
    jb .bi32
    cmp rax,460
    jb .bi32
    cmp rax,470
    jb .bdouble
    cmp rax,480
    jb .bstring
    cmp rax,999
    je .bstring
    cmp rax,1000
    jb .bunknown
    cmp rax,1010
    jb .bstring
    cmp rax,1060
    jb .bdouble
    cmp rax,1071
    jb .bi16
    cmp rax,1071
    je .bi32
.bunknown:
    jmp .parsefail
.bstring:
    mov r12,[rbx+DX_POS]
    mov [rbp-48],r12
.bscan:
    cmp r12,[rbx+DX_LEN]
    jae .parsefail
    mov rax,[rbx+DX_BUF]
    cmp byte [rax+r12],0
    je .bstrdone
    inc r12
    jmp .bscan
.bstrdone:
    mov rax,[rbx+DX_BUF]
    add rax,[rbp-48]
    mov [rbx+DX_VPTR],rax
    mov rax,r12
    sub rax,[rbp-48]
    mov [rbx+DX_VLEN],rax
    lea rax,[r12+1]
    mov [rbx+DX_POS],rax
    mov rsi,[rbx+DX_VPTR]
    mov rdx,[rbx+DX_VLEN]
    call DxfParseNum
    mov [rbx+DX_VINT],rax
    movsd [rbx+DX_VDBL],xmm0
    mov eax,1
    jmp .ret
.bchunk:
    mov r12,[rbx+DX_POS]
    cmp r12,[rbx+DX_LEN]
    jae .parsefail
    mov rax,[rbx+DX_BUF]
    movzx eax,byte [rax+r12]
    inc r12
    mov [rbx+DX_VLEN],rax
    lea rax,[r12+rax]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    add rax,r12
    mov [rbx+DX_VPTR],rax
    mov rax,[rbx+DX_VLEN]
    add rax,r12
    mov [rbx+DX_POS],rax
    mov qword [rbx+DX_VINT],0
    xorpd xmm0,xmm0
    movsd [rbx+DX_VDBL],xmm0
    mov eax,1
    jmp .ret
.bdouble:
    mov r12,[rbx+DX_POS]
    lea rax,[r12+8]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    movsd xmm0,[rax+r12]
    movsd [rbx+DX_VDBL],xmm0
    cvttsd2si rax,xmm0
    mov [rbx+DX_VINT],rax
    lea rax,[rax]                 ; (vptr numerique : debut valeur)
    mov rax,[rbx+DX_BUF]
    add rax,r12
    mov [rbx+DX_VPTR],rax
    mov qword [rbx+DX_VLEN],8
    add r12,8
    mov [rbx+DX_POS],r12
    mov eax,1
    jmp .ret
.bi8:
    mov r12,[rbx+DX_POS]
    cmp r12,[rbx+DX_LEN]
    jae .parsefail
    mov rax,[rbx+DX_BUF]
    movsx eax,byte [rax+r12]
    inc r12
    jmp .bintdone
.bi16:
    mov r12,[rbx+DX_POS]
    lea rax,[r12+2]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    movsx eax,word [rax+r12]
    add r12,2
    jmp .bintdone
.bi32:
    mov r12,[rbx+DX_POS]
    lea rax,[r12+4]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    movsxd rax,dword [rax+r12]
    add r12,4
    jmp .bintdone
.bi64:
    mov r12,[rbx+DX_POS]
    lea rax,[r12+8]
    cmp rax,[rbx+DX_LEN]
    ja .parsefail
    mov rax,[rbx+DX_BUF]
    mov rax,[rax+r12]
    add r12,8
.bintdone:
    mov [rbx+DX_VINT],rax
    cvtsi2sd xmm0,rax
    movsd [rbx+DX_VDBL],xmm0
    mov rax,[rbx+DX_BUF]
    add rax,[rbx+DX_POS]
    mov [rbx+DX_VPTR],rax
    mov rax,r12
    sub rax,[rbx+DX_POS]
    mov [rbx+DX_VLEN],rax
    mov [rbx+DX_POS],r12
    mov eax,1
.ret:
    add rsp,64
    pop r13
    pop r12
    pop rbp
    ret

section .data
align 8
DxfBulgeEps: dq 0.001
DxfD16:     dq 16.0
DxfD1000:   dq 1000.0
section .text

; DxfSinCos(xmm0=angle) -> xmm0=sin, xmm1=cos (x87 fsincos, maison)
DxfSinCos:
    sub rsp,24
    movsd [rsp],xmm0
    fld qword [rsp]
    fsincos
    fstp qword [rsp+8]            ; cos (ST0 apres fsincos)
    fstp qword [rsp]              ; sin
    movsd xmm0,[rsp]
    movsd xmm1,[rsp+8]
    add rsp,24
    ret

; DxfAtan2(xmm0=y, xmm1=x) -> xmm0=atan2(y,x)
DxfAtan2:
    sub rsp,24
    movsd [rsp],xmm0
    movsd [rsp+8],xmm1
    fld qword [rsp]
    fld qword [rsp+8]
    fpatan
    fstp qword [rsp]
    movsd xmm0,[rsp]
    add rsp,24
    ret

; DxfAtan(xmm0=v) -> xmm0=atan(v)
DxfAtan:
    sub rsp,24
    movsd [rsp],xmm0
    fld qword [rsp]
    fld1
    fpatan
    fstp qword [rsp]
    movsd xmm0,[rsp]
    add rsp,24
    ret

; DxfBBoxPt(xmm0=x, xmm1=y) : etend la bbox si fini et |coord|<=1e12
DxfBBoxPt:
    comisd xmm0,xmm0
    jp .ret
    comisd xmm1,xmm1
    jp .ret
    movsd xmm2,xmm0
    andps xmm2,[rel DxfAbsMask]
    comisd xmm2,[rel DxfMaxCoord]
    ja .ret
    movsd xmm2,xmm1
    andps xmm2,[rel DxfAbsMask]
    comisd xmm2,[rel DxfMaxCoord]
    ja .ret
    cmp qword [rbx+DX_HASBB],0
    jne .upd
    movsd [rbx+DX_BBMINX],xmm0
    movsd [rbx+DX_BBMAXX],xmm0
    movsd [rbx+DX_BBMINY],xmm1
    movsd [rbx+DX_BBMAXY],xmm1
    mov qword [rbx+DX_HASBB],1
    ret
.upd:
    comisd xmm0,[rbx+DX_BBMINX]
    jae .x2
    movsd [rbx+DX_BBMINX],xmm0
.x2:
    comisd xmm0,[rbx+DX_BBMAXX]
    jbe .y1
    movsd [rbx+DX_BBMAXX],xmm0
.y1:
    comisd xmm1,[rbx+DX_BBMINY]
    jae .y2
    movsd [rbx+DX_BBMINY],xmm1
.y2:
    comisd xmm1,[rbx+DX_BBMAXY]
    jbe .ret
    movsd [rbx+DX_BBMAXY],xmm1
.ret:
    ret

; DxfArcParams(xmm0=x1,xmm1=y1,xmm2=x2,xmm3=y2,xmm4=bulge)
; -> DX_ARC* (centre, rayon, angle depart, balayage signe=4*atan(bulge),
; positif=CCW), eax 1/0. Bulge DXF : tan(angle inclus/4).
DxfArcParams:
    push rbp
    mov rbp,rsp
    sub rsp,96
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    movsd [rbp-40],xmm4
    movsd xmm5,xmm2
    subsd xmm5,xmm0               ; dx
    movsd [rbp-48],xmm5
    movsd xmm6,xmm3
    subsd xmm6,xmm1               ; dy
    movsd [rbp-56],xmm6
    movsd xmm7,xmm5
    mulsd xmm7,xmm5
    movsd xmm5,xmm6
    mulsd xmm5,xmm6
    addsd xmm7,xmm5
    sqrtsd xmm7,xmm7              ; L
    movsd [rbp-64],xmm7
    comisd xmm7,[rel DxfEps]
    jbe .fail
    movsd xmm0,[rbp-40]
    call DxfAtan
    mulsd xmm0,[rel DxfD4]
    movsd [rbx+DX_ARCSWEEP],xmm0
    ; offset = (L/2)*(1-b*b)/(2*b) le long de la normale gauche unitaire
    movsd xmm0,[rbp-40]
    mulsd xmm0,xmm0
    movsd xmm1,[rel DxfD1]
    subsd xmm1,xmm0               ; 1-b*b
    movsd xmm0,[rbp-64]
    divsd xmm0,[rel DxfD2]        ; L/2
    movsd [rbp-72],xmm0
    mulsd xmm0,xmm1
    movsd xmm1,[rbp-40]
    addsd xmm1,xmm1               ; 2b
    divsd xmm0,xmm1
    movsd [rbp-80],xmm0           ; offset signe
    ; centre = milieu + (-dy/L, dx/L)*offset
    movsd xmm0,[rbp-8]
    addsd xmm0,[rbp-24]
    divsd xmm0,[rel DxfD2]
    movsd xmm1,[rbp-56]
    divsd xmm1,[rbp-64]
    mulsd xmm1,[rbp-80]
    subsd xmm0,xmm1
    movsd [rbx+DX_ARCCX],xmm0
    movsd xmm0,[rbp-16]
    addsd xmm0,[rbp-32]
    divsd xmm0,[rel DxfD2]
    movsd xmm1,[rbp-48]
    divsd xmm1,[rbp-64]
    mulsd xmm1,[rbp-80]
    addsd xmm0,xmm1
    movsd [rbx+DX_ARCCY],xmm0
    movsd xmm0,[rbp-72]
    mulsd xmm0,xmm0
    movsd xmm1,[rbp-80]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    movsd [rbx+DX_ARCR],xmm0
    movsd xmm0,[rbp-16]
    subsd xmm0,[rbx+DX_ARCCY]
    movsd xmm1,[rbp-8]
    subsd xmm1,[rbx+DX_ARCCX]
    call DxfAtan2
    movsd [rbx+DX_ARCSTART],xmm0
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; DxfBBoxArcRad(xmm0=cx,xmm1=cy,xmm2=r,xmm3=start,xmm4=sweep)
DxfBBoxArcRad:
    push rbp
    mov rbp,rsp
    sub rsp,128
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    movsd [rbp-40],xmm4
    comisd xmm2,[rel DxfD0]
    jbe .done
    movsd xmm0,xmm4
    andps xmm0,[rel DxfAbsMask]
    mulsd xmm0,[rel DxfD16]
    mulsd xmm0,[rel DxfD16]
    mulsd xmm0,[rel DxfD05]
    divsd xmm0,[rel DxfPi]
    roundsd xmm0,xmm0,2           ; ceil, pas ~1,4 degre
    cvttsd2si rax,xmm0
    cmp rax,16
    jge .n1
    mov rax,16
.n1:
    cmp rax,1024
    jle .n2
    mov rax,1024
.n2:
    mov [rbp-48],rax              ; n
    mov qword [rbp-56],0          ; i
.loop:
    mov rax,[rbp-56]
    cmp rax,[rbp-48]
    ja .done
    cvtsi2sd xmm0,rax
    mov rax,[rbp-48]
    cvtsi2sd xmm1,rax
    divsd xmm0,xmm1
    mulsd xmm0,[rbp-40]
    addsd xmm0,[rbp-32]
    call DxfSinCos                ; xmm0 sin, xmm1 cos
    mulsd xmm1,[rbp-24]
    addsd xmm1,[rbp-8]
    mulsd xmm0,[rbp-24]
    addsd xmm0,[rbp-16]
    movsd xmm2,xmm0
    movsd xmm0,xmm1
    movsd xmm1,xmm2
    call DxfBBoxPt
    inc qword [rbp-56]
    jmp .loop
.done:
    leave
    ret

; DxfBBoxBulge(xmm0=x1,xmm1=y1,xmm2=x2,xmm3=y2,xmm4=bulge)
DxfBBoxBulge:
    push rbp
    mov rbp,rsp
    sub rsp,96
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    movsd [rbp-40],xmm4
    movsd xmm5,xmm4
    andps xmm5,[rel DxfAbsMask]
    comisd xmm5,[rel DxfBulgeEps]
    jae .arc
    call DxfBBoxPt                ; xmm0,xmm1 deja
    movsd xmm0,[rbp-24]
    movsd xmm1,[rbp-32]
    call DxfBBoxPt
    leave
    ret
.arc:
    movsd xmm0,[rbp-8]
    movsd xmm1,[rbp-16]
    movsd xmm2,[rbp-24]
    movsd xmm3,[rbp-32]
    movsd xmm4,[rbp-40]
    call DxfArcParams
    test eax,eax
    jz .done
    movsd xmm0,[rbx+DX_ARCCX]
    movsd xmm1,[rbx+DX_ARCCY]
    movsd xmm2,[rbx+DX_ARCR]
    movsd xmm3,[rbx+DX_ARCSTART]
    movsd xmm4,[rbx+DX_ARCSWEEP]
    call DxfBBoxArcRad
.done:
    leave
    ret

; DxfTransform(xmm0=x monde, xmm1=y monde) -> xmm0,xmm1 device
; (centres de pixels aux coordonnees entieres, y inverse)
DxfTransform:
    subsd xmm0,[rbx+DX_BBMINX]
    mulsd xmm0,[rbx+DX_SCALE]
    addsd xmm0,[rbx+DX_MAPOX]
    movsd xmm2,[rbx+DX_BBMAXY]
    subsd xmm2,xmm1
    mulsd xmm2,[rbx+DX_SCALE]
    addsd xmm2,[rbx+DX_MAPOY]
    movsd xmm1,xmm2
    ret

; DxfBlendPx(edi=x, esi=y, edx=couleur BGRA, ecx=alpha 0..255)
; source-over sur fond opaque, alpha sortie force 255. Feuille.
DxfBlendPx:
    test edi,edi
    js .ret
    test esi,esi
    js .ret
    cmp rdi,[rbx+DX_OUTW]
    jae .ret
    cmp rsi,[rbx+DX_OUTH]
    jae .ret
    test ecx,ecx
    jle .ret
    cmp ecx,255
    jbe .aok
    mov ecx,255
.aok:
    mov r8d,edx                   ; src
    mov r10d,255
    sub r10d,ecx                  ; inv
    mov rax,[rbx+DX_INFO]
    mov r11,[rax+INF_OUTPTR]
    mov rax,rsi
    imul rax,[rbx+DX_OUTW]
    add rax,rdi
    lea r11,[r11+rax*4]
    mov r9d,[r11]                 ; dst
    ; canal B (bits 0-7), puis G, puis R : meme formule
    movzx eax,r8b
    imul eax,ecx
    movzx edx,r9b
    imul edx,r10d
    add eax,edx
    add eax,128
    imul eax,257
    shr eax,16
    mov [r11],al
    mov eax,r8d
    shr eax,8
    movzx eax,al
    imul eax,ecx
    mov eax,r9d
    shr eax,8
    movzx edx,al
    mov eax,r8d
    shr eax,8
    movzx eax,al
    imul eax,ecx
    imul edx,r10d
    add eax,edx
    add eax,128
    imul eax,257
    shr eax,16
    mov [r11+1],al
    mov eax,r8d
    shr eax,16
    movzx eax,al
    imul eax,ecx
    mov edx,r9d
    shr edx,16
    movzx edx,dl
    imul edx,r10d
    add eax,edx
    add eax,128
    imul eax,257
    shr eax,16
    mov [r11+2],al
    mov byte [r11+3],255
.ret:
    ret

; DxfPlotAA(xmm0=x, xmm1=y, edx=couleur, ecx=alpha de base)
; splat bilineaire 2x2 autour du point device.
DxfPlotAA:
    push rbp
    mov rbp,rsp
    sub rsp,96
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    mov [rbp-24],rdx
    mov [rbp-32],rcx
    comisd xmm0,xmm0
    jp .done
    comisd xmm1,xmm1
    jp .done
    roundsd xmm2,xmm0,1           ; floor x
    movsd [rbp-40],xmm2
    cvttsd2si rax,xmm2
    mov [rbp-48],rax              ; ix
    movsd xmm3,xmm0
    subsd xmm3,xmm2
    movsd [rbp-56],xmm3           ; fx
    roundsd xmm2,xmm1,1
    cvttsd2si rax,xmm2
    mov [rbp-64],rax              ; iy
    movsd xmm3,xmm1
    subsd xmm3,xmm2
    movsd [rbp-72],xmm3           ; fy
    ; (ix,iy) poids (1-fx)(1-fy)
    movsd xmm0,[rel DxfD1]
    subsd xmm0,[rbp-56]
    movsd xmm1,[rel DxfD1]
    subsd xmm1,[rbp-72]
    mulsd xmm0,xmm1
    call .alpha
    mov rdi,[rbp-48]
    mov rsi,[rbp-64]
    mov rdx,[rbp-24]
    call DxfBlendPx
    ; (ix+1,iy) fx(1-fy)
    movsd xmm0,[rbp-56]
    movsd xmm1,[rel DxfD1]
    subsd xmm1,[rbp-72]
    mulsd xmm0,xmm1
    call .alpha
    mov rdi,[rbp-48]
    inc rdi
    mov rsi,[rbp-64]
    mov rdx,[rbp-24]
    call DxfBlendPx
    ; (ix,iy+1) (1-fx)fy
    movsd xmm0,[rel DxfD1]
    subsd xmm0,[rbp-56]
    mulsd xmm0,[rbp-72]
    call .alpha
    mov rdi,[rbp-48]
    mov rsi,[rbp-64]
    inc rsi
    mov rdx,[rbp-24]
    call DxfBlendPx
    ; (ix+1,iy+1) fx*fy
    movsd xmm0,[rbp-56]
    mulsd xmm0,[rbp-72]
    call .alpha
    mov rdi,[rbp-48]
    inc rdi
    mov rsi,[rbp-64]
    inc rsi
    mov rdx,[rbp-24]
    call DxfBlendPx
.done:
    leave
    ret
.alpha:                           ; xmm0 poids -> ecx alpha
    mov rax,[rbp-32]
    cvtsi2sd xmm1,rax
    mulsd xmm0,xmm1
    addsd xmm0,[rel DxfD05]
    cvttsd2si rcx,xmm0
    ret

; DxfDrawSegDev(xmm0=x1,xmm1=y1,xmm2=x2,xmm3=y2, edx=couleur)
; clip Liang-Barsky au canevas elargi, splats tous les 0,5 px.
DxfDrawSegDev:
    push rbp
    mov rbp,rsp
    sub rsp,256
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    mov [rbp-40],rdx
    comisd xmm0,xmm0
    jp .done
    comisd xmm1,xmm1
    jp .done
    comisd xmm2,xmm2
    jp .done
    comisd xmm3,xmm3
    jp .done
    movsd xmm4,xmm2
    subsd xmm4,xmm0
    movsd [rbp-48],xmm4           ; dx
    movsd xmm5,xmm3
    subsd xmm5,xmm1
    movsd [rbp-56],xmm5           ; dy
    xorpd xmm0,xmm0
    movsd [rbp-64],xmm0           ; t0
    movsd xmm0,[rel DxfD1]
    movsd [rbp-72],xmm0           ; t1
    ; p[4] base -104, q[4] base -136 (indexation ascendante)
    movsd xmm0,[rbp-48]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbp-104],xmm0          ; p0=-dx
    movsd xmm0,[rbp-48]
    movsd [rbp-96],xmm0           ; p1=dx
    movsd xmm0,[rbp-56]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbp-88],xmm0           ; p2=-dy
    movsd xmm0,[rbp-56]
    movsd [rbp-80],xmm0           ; p3=dy
    movsd xmm0,[rbp-8]
    addsd xmm0,[rel DxfD2]        ; q0=x1-(-2)
    movsd [rbp-136],xmm0
    mov rax,[rbx+DX_OUTW]
    inc rax
    cvtsi2sd xmm0,rax
    subsd xmm0,[rbp-24]
    addsd xmm0,[rbp-48]           ; q1=(outW+1)-x1
    movsd [rbp-128],xmm0
    movsd xmm0,[rbp-16]
    addsd xmm0,[rel DxfD2]        ; q2=y1-(-2)
    movsd [rbp-120],xmm0
    mov rax,[rbx+DX_OUTH]
    inc rax
    cvtsi2sd xmm0,rax
    subsd xmm0,[rbp-32]
    addsd xmm0,[rbp-56]           ; q3=(outH+1)-y1
    movsd [rbp-112],xmm0
    mov qword [rbp-144],0         ; bord i
.cliploop:
    cmp qword [rbp-144],4
    jae .clipdone
    mov rax,[rbp-144]
    lea rcx,[rbp-104]
    movsd xmm0,[rcx+rax*8]        ; p
    lea rcx,[rbp-136]
    movsd xmm1,[rcx+rax*8]        ; q
    xorpd xmm2,xmm2
    comisd xmm0,xmm2
    jne .pnonzero
    comisd xmm1,xmm2
    jb .done                      ; parallele dehors
    jmp .clipnext
.pnonzero:
    movsd xmm2,xmm1
    divsd xmm2,xmm0               ; r=q/p
    xorpd xmm3,xmm3
    comisd xmm0,xmm3
    jae .ppos
    comisd xmm2,[rbp-64]
    jbe .clipnext
    movsd [rbp-64],xmm2
    jmp .clipnext
.ppos:
    comisd xmm2,[rbp-72]
    jae .clipnext
    movsd [rbp-72],xmm2
.clipnext:
    movsd xmm0,[rbp-64]
    comisd xmm0,[rbp-72]
    ja .done
    inc qword [rbp-144]
    jmp .cliploop
.clipdone:
    ; extremites clippees
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rbp-64]
    addsd xmm0,[rbp-8]
    movsd [rbp-152],xmm0          ; cx1
    movsd xmm0,[rbp-56]
    mulsd xmm0,[rbp-64]
    addsd xmm0,[rbp-16]
    movsd [rbp-160],xmm0          ; cy1
    movsd xmm0,[rbp-48]
    mulsd xmm0,[rbp-72]
    addsd xmm0,[rbp-8]
    movsd [rbp-168],xmm0          ; cx2
    movsd xmm0,[rbp-56]
    mulsd xmm0,[rbp-72]
    addsd xmm0,[rbp-16]
    movsd [rbp-176],xmm0          ; cy2
    movsd xmm0,[rbp-168]
    subsd xmm0,[rbp-152]
    movsd xmm1,[rbp-176]
    subsd xmm1,[rbp-160]
    movsd [rbp-48],xmm0           ; dx clippe
    movsd [rbp-56],xmm1
    mulsd xmm0,xmm0
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0
    addsd xmm0,xmm0               ; 2*longueur
    roundsd xmm0,xmm0,2
    cvttsd2si rax,xmm0
    cmp rax,1
    jge .steps1
    mov rax,1
.steps1:
    cmp rax,8192
    jle .steps2
    mov rax,8192
.steps2:
    mov [rbp-184],rax             ; pas
    mov rcx,[rbx+DX_INFO]
    mov rdx,rax
    shr rdx,1
    add rdx,32
    call BudgetCharge
    test eax,eax
    jnz .budgetok
    mov qword [rbx+DX_BUDGETERR],1
    jmp .done
.budgetok:
    ; ---- Xiaolin Wu : 2 pixels par pas sur l'axe majeur, couverture
    mov qword [rbp-192],0         ; steep
    movsd xmm0,[rbp-48]
    andps xmm0,[rel DxfAbsMask]
    movsd xmm1,[rbp-56]
    andps xmm1,[rel DxfAbsMask]
    comisd xmm1,xmm0
    jbe .wunosteep
    mov qword [rbp-192],1
    ; echanger x/y des deux extremites clippees
    movsd xmm0,[rbp-152]
    movsd xmm1,[rbp-160]
    movsd [rbp-152],xmm1
    movsd [rbp-160],xmm0
    movsd xmm0,[rbp-168]
    movsd xmm1,[rbp-176]
    movsd [rbp-168],xmm1
    movsd [rbp-176],xmm0
    movsd xmm0,[rbp-48]
    movsd xmm1,[rbp-56]
    movsd [rbp-48],xmm1
    movsd [rbp-56],xmm0
.wunosteep:
    movsd xmm0,[rbp-168]
    comisd xmm0,[rbp-152]
    jae .wuordered
    movsd xmm0,[rbp-152]
    movsd xmm1,[rbp-168]
    movsd [rbp-152],xmm1
    movsd [rbp-168],xmm0
    movsd xmm0,[rbp-160]
    movsd xmm1,[rbp-176]
    movsd [rbp-160],xmm1
    movsd [rbp-176],xmm0
    movsd xmm0,[rbp-48]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbp-48],xmm0
    movsd xmm0,[rbp-56]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbp-56],xmm0
.wuordered:
    movsd xmm0,[rbp-48]
    comisd xmm0,[rel DxfEps]
    ja .wugrad
    ; point unique
    movsd xmm0,[rbp-152]
    movsd xmm1,[rbp-160]
    cmp qword [rbp-192],0
    je .wupt
    movsd xmm2,xmm0
    movsd xmm0,xmm1
    movsd xmm1,xmm2
.wupt:
    mov rdx,[rbp-40]
    mov ecx,255
    call DxfPlotAA
    jmp .done
.wugrad:
    movsd xmm0,[rbp-56]
    divsd xmm0,[rbp-48]
    movsd [rbp-200],xmm0          ; gradient
    ; extremite 1
    movsd xmm0,[rbp-152]
    roundsd xmm0,xmm0,0
    cvttsd2si rax,xmm0
    mov [rbp-216],rax             ; xend1
    cvtsi2sd xmm1,rax
    subsd xmm1,[rbp-152]
    mulsd xmm1,[rbp-200]
    addsd xmm1,[rbp-160]
    movsd [rbp-232],xmm1          ; yend1
    movsd xmm0,[rbp-152]
    addsd xmm0,[rel DxfD05]
    roundsd xmm1,xmm0,1
    subsd xmm0,xmm1               ; fpart(x1+0.5)
    movsd xmm1,[rel DxfD1]
    subsd xmm1,xmm0
    movsd [rbp-240],xmm1          ; xgap1 = rfpart
    mov rdi,[rbp-216]
    movsd xmm0,[rbp-232]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1            ; floor(yend1)
    subsd xmm0,xmm1               ; fpart
    movsd xmm2,[rel DxfD1]
    subsd xmm2,xmm0
    mulsd xmm2,[rbp-240]
    movsd [rbp-248],xmm0          ; fpart garde
    movsd xmm0,xmm2
    call .wuplot
    mov rdi,[rbp-216]
    movsd xmm0,[rbp-232]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1
    inc rsi
    movsd xmm0,[rbp-248]
    mulsd xmm0,[rbp-240]
    call .wuplot
    movsd xmm0,[rbp-232]
    addsd xmm0,[rbp-200]
    movsd [rbp-208],xmm0          ; intery
    ; extremite 2
    movsd xmm0,[rbp-168]
    roundsd xmm0,xmm0,0
    cvttsd2si rax,xmm0
    mov [rbp-224],rax             ; xend2
    cvtsi2sd xmm1,rax
    subsd xmm1,[rbp-168]
    mulsd xmm1,[rbp-200]
    addsd xmm1,[rbp-176]
    movsd [rbp-232],xmm1          ; yend2
    movsd xmm0,[rbp-168]
    addsd xmm0,[rel DxfD05]
    roundsd xmm1,xmm0,1
    subsd xmm0,xmm1
    movsd [rbp-240],xmm0          ; xgap2 = fpart(x2+0.5)
    mov rdi,[rbp-224]
    movsd xmm0,[rbp-232]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1
    subsd xmm0,xmm1
    movsd [rbp-248],xmm0
    movsd xmm2,[rel DxfD1]
    subsd xmm2,xmm0
    mulsd xmm2,[rbp-240]
    movsd xmm0,xmm2
    call .wuplot
    mov rdi,[rbp-224]
    movsd xmm0,[rbp-232]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1
    inc rsi
    movsd xmm0,[rbp-248]
    mulsd xmm0,[rbp-240]
    call .wuplot
    ; boucle interieure
    mov rax,[rbp-216]
    inc rax
    mov [rbp-144],rax             ; x
.wuloop:
    mov rax,[rbp-144]
    cmp rax,[rbp-224]
    jae .done
    mov rdi,rax
    movsd xmm0,[rbp-208]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1
    subsd xmm0,xmm1
    movsd [rbp-248],xmm0
    movsd xmm2,[rel DxfD1]
    subsd xmm2,xmm0
    movsd xmm0,xmm2
    call .wuplot
    mov rdi,[rbp-144]
    movsd xmm0,[rbp-208]
    roundsd xmm1,xmm0,1
    cvttsd2si rsi,xmm1
    inc rsi
    movsd xmm0,[rbp-248]
    call .wuplot
    movsd xmm0,[rbp-208]
    addsd xmm0,[rbp-200]
    movsd [rbp-208],xmm0
    inc qword [rbp-144]
    jmp .wuloop
.done:
    leave
    ret
.wuplot:                          ; edi=x, esi=y, xmm0=couverture 0..1
    cmp qword [rbp-192],0
    je .wuplotgo
    mov eax,edi
    mov edi,esi
    mov esi,eax
.wuplotgo:
    mulsd xmm0,[rel DxfD255]
    addsd xmm0,[rel DxfD05]
    cvttsd2si rcx,xmm0
    mov rdx,[rbp-40]
    jmp DxfBlendPx

; DxfDrawSegWorld(xmm0=x1,xmm1=y1,xmm2=x2,xmm3=y2, edx=couleur)
DxfDrawSegWorld:
    push rbp
    mov rbp,rsp
    sub rsp,64
    movsd [rbp-8],xmm2
    movsd [rbp-16],xmm3
    mov [rbp-24],rdx
    call DxfTransform
    movsd [rbp-32],xmm0
    movsd [rbp-40],xmm1
    movsd xmm0,[rbp-8]
    movsd xmm1,[rbp-16]
    call DxfTransform
    movsd xmm2,xmm0
    movsd xmm3,xmm1
    movsd xmm0,[rbp-32]
    movsd xmm1,[rbp-40]
    mov rdx,[rbp-24]
    call DxfDrawSegDev
    leave
    ret

; DxfDrawArcRad(xmm0=cx,xmm1=cy,xmm2=r,xmm3=start,xmm4=sweep, edx=coul.)
DxfDrawArcRad:
    push rbp
    mov rbp,rsp
    sub rsp,160
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    movsd [rbp-40],xmm4
    mov [rbp-48],rdx
    comisd xmm2,[rel DxfD0]
    jbe .done
    comisd xmm2,[rel DxfMaxCoord]
    ja .done
    movsd xmm0,xmm4
    andps xmm0,[rel DxfAbsMask]
    mulsd xmm0,[rbp-24]
    mulsd xmm0,[rbx+DX_SCALE]
    divsd xmm0,[rel DxfD2]
    roundsd xmm0,xmm0,2
    cvttsd2si rax,xmm0
    cmp rax,4
    jge .n1
    mov rax,4
.n1:
    cmp rax,1024
    jle .n2
    mov rax,1024
.n2:
    mov [rbp-56],rax
    ; point precedent (i=0)
    movsd xmm0,[rbp-32]
    call DxfSinCos
    mulsd xmm1,[rbp-24]
    addsd xmm1,[rbp-8]
    movsd [rbp-64],xmm1           ; prevx
    mulsd xmm0,[rbp-24]
    addsd xmm0,[rbp-16]
    movsd [rbp-72],xmm0           ; prevy
    mov qword [rbp-80],1
.loop:
    mov rax,[rbp-80]
    cmp rax,[rbp-56]
    ja .done
    cvtsi2sd xmm0,rax
    mov rax,[rbp-56]
    cvtsi2sd xmm1,rax
    divsd xmm0,xmm1
    mulsd xmm0,[rbp-40]
    addsd xmm0,[rbp-32]
    call DxfSinCos
    mulsd xmm1,[rbp-24]
    addsd xmm1,[rbp-8]
    movsd [rbp-88],xmm1           ; curx
    mulsd xmm0,[rbp-24]
    addsd xmm0,[rbp-16]
    movsd [rbp-96],xmm0           ; cury
    movsd xmm0,[rbp-64]
    movsd xmm1,[rbp-72]
    movsd xmm2,[rbp-88]
    movsd xmm3,[rbp-96]
    mov rdx,[rbp-48]
    call DxfDrawSegWorld
    movsd xmm0,[rbp-88]
    movsd [rbp-64],xmm0
    movsd xmm0,[rbp-96]
    movsd [rbp-72],xmm0
    inc qword [rbp-80]
    jmp .loop
.done:
    leave
    ret

; DxfDrawBulgeWorld(xmm0=x1,xmm1=y1,xmm2=x2,xmm3=y2,xmm4=bulge,edx=coul)
DxfDrawBulgeWorld:
    push rbp
    mov rbp,rsp
    sub rsp,96
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    movsd [rbp-32],xmm3
    movsd [rbp-40],xmm4
    mov [rbp-48],rdx
    movsd xmm5,xmm4
    andps xmm5,[rel DxfAbsMask]
    comisd xmm5,[rel DxfBulgeEps]
    jae .arc
    mov rdx,[rbp-48]
    call DxfDrawSegWorld
    leave
    ret
.arc:
    movsd xmm0,[rbp-8]
    movsd xmm1,[rbp-16]
    movsd xmm2,[rbp-24]
    movsd xmm3,[rbp-32]
    movsd xmm4,[rbp-40]
    call DxfArcParams
    test eax,eax
    jz .done
    movsd xmm0,[rbx+DX_ARCCX]
    movsd xmm1,[rbx+DX_ARCCY]
    movsd xmm2,[rbx+DX_ARCR]
    movsd xmm3,[rbx+DX_ARCSTART]
    movsd xmm4,[rbx+DX_ARCSWEEP]
    mov rdx,[rbp-48]
    call DxfDrawArcRad
.done:
    leave
    ret

; DxfFillDiscDev(xmm0=cx,xmm1=cy,xmm2=rayon px, edx=couleur)
DxfFillDiscDev:
    push rbp
    mov rbp,rsp
    sub rsp,128
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    mov [rbp-32],rdx
    comisd xmm2,[rel DxfD0]
    jbe .done
    movsd xmm0,[rel DxfD60]
    comisd xmm2,xmm0
    jbe .rok
    movsd [rbp-24],xmm0
.rok:
    movsd xmm0,[rbp-8]
    subsd xmm0,[rbp-24]
    subsd xmm0,[rel DxfD1]
    roundsd xmm0,xmm0,1
    cvttsd2si rax,xmm0
    test rax,rax
    jns .x0
    xor eax,eax
.x0:
    mov [rbp-40],rax
    movsd xmm0,[rbp-8]
    addsd xmm0,[rbp-24]
    addsd xmm0,[rel DxfD1]
    roundsd xmm0,xmm0,2
    cvttsd2si rax,xmm0
    mov rcx,[rbx+DX_OUTW]
    dec rcx
    cmp rax,rcx
    jle .x1
    mov rax,rcx
.x1:
    mov [rbp-48],rax
    movsd xmm0,[rbp-16]
    subsd xmm0,[rbp-24]
    subsd xmm0,[rel DxfD1]
    roundsd xmm0,xmm0,1
    cvttsd2si rax,xmm0
    test rax,rax
    jns .y0
    xor eax,eax
.y0:
    mov [rbp-56],rax
    movsd xmm0,[rbp-16]
    addsd xmm0,[rbp-24]
    addsd xmm0,[rel DxfD1]
    roundsd xmm0,xmm0,2
    cvttsd2si rax,xmm0
    mov rcx,[rbx+DX_OUTH]
    dec rcx
    cmp rax,rcx
    jle .y1
    mov rax,rcx
.y1:
    mov [rbp-64],rax
    mov rax,[rbp-48]
    sub rax,[rbp-40]
    inc rax
    mov rcx,[rbp-64]
    sub rcx,[rbp-56]
    inc rcx
    imul rax,rcx
    shr rax,3
    add rax,32
    mov rcx,[rbx+DX_INFO]
    mov rdx,rax
    call BudgetCharge
    test eax,eax
    jnz .budgetok
    mov qword [rbx+DX_BUDGETERR],1
    jmp .done
.budgetok:
    mov rax,[rbp-56]
    mov [rbp-72],rax              ; y
.yloop:
    mov rax,[rbp-72]
    cmp rax,[rbp-64]
    ja .done
    mov rax,[rbp-40]
    mov [rbp-80],rax              ; x
.xloop:
    mov rax,[rbp-80]
    cmp rax,[rbp-48]
    ja .xdone
    cvtsi2sd xmm0,rax
    subsd xmm0,[rbp-8]
    mulsd xmm0,xmm0
    mov rax,[rbp-72]
    cvtsi2sd xmm1,rax
    subsd xmm1,[rbp-16]
    mulsd xmm1,xmm1
    addsd xmm0,xmm1
    sqrtsd xmm0,xmm0              ; dist
    comisd xmm0,[rbp-24]
    ja .edge
    mov ecx,255
    jmp .plot
.edge:
    movsd xmm1,[rbp-24]
    addsd xmm1,[rel DxfD05]
    comisd xmm0,xmm1
    ja .next
    mov ecx,96
.plot:
    mov rdi,[rbp-80]
    mov rsi,[rbp-72]
    mov rdx,[rbp-32]
    call DxfBlendPx
.next:
    inc qword [rbp-80]
    jmp .xloop
.xdone:
    inc qword [rbp-72]
    jmp .yloop
.done:
    leave
    ret

; DxfAciColor(eax=ACI 0..255) -> eax BGRA opaque. 7=noir (fond blanc),
; 1-9 et 250-255 exacts, 10-249 roue HSV 24 teintes x 10 nuances.
DxfAciColor:
    push rbp
    mov rbp,rsp
    sub rsp,96
    cmp eax,1
    jb .black
    cmp eax,9
    ja .not19
    lea rcx,[rel DxfAci19]
    mov eax,[rcx+rax*4-4]
    leave
    ret
.not19:
    cmp eax,250
    jb .hsv
    cmp eax,255
    ja .black
    lea rcx,[rel DxfAciGray]
    sub eax,250
    mov eax,[rcx+rax*4]
    leave
    ret
.black:
    mov eax,0xFF000000
    leave
    ret
.hsv:
    sub eax,10
    xor edx,edx
    mov ecx,10
    div ecx                       ; eax=teinte 0..23, edx=nuance 0..9
    mov [rbp-8],rax
    mov [rbp-16],rdx
    lea rcx,[rel DxfAciV]
    movzx eax,byte [rcx+rdx]
    cvtsi2sd xmm0,rax
    movsd [rbp-24],xmm0           ; V
    lea rcx,[rel DxfAciS]
    movzx eax,byte [rcx+rdx]
    cvtsi2sd xmm0,rax
    divsd xmm0,[rel DxfD255]
    movsd [rbp-32],xmm0           ; S 0..1
    mov rax,[rbp-8]
    imul rax,15                   ; H degres
    mov [rbp-40],rax
    xor edx,edx
    mov ecx,60
    div ecx                       ; eax secteur, edx reste
    mov [rbp-48],rax
    cvtsi2sd xmm0,rdx
    divsd xmm0,[rel DxfD60]
    movsd [rbp-56],xmm0           ; f
    ; p=V(1-S), q=V(1-S*f), t=V(1-S(1-f))
    movsd xmm0,[rel DxfD1]
    subsd xmm0,[rbp-32]
    mulsd xmm0,[rbp-24]
    movsd [rbp-64],xmm0           ; p
    movsd xmm0,[rbp-32]
    mulsd xmm0,[rbp-56]
    movsd xmm1,[rel DxfD1]
    subsd xmm1,xmm0
    mulsd xmm1,[rbp-24]
    movsd [rbp-72],xmm1           ; q
    movsd xmm0,[rel DxfD1]
    subsd xmm0,[rbp-56]
    mulsd xmm0,[rbp-32]
    movsd xmm1,[rel DxfD1]
    subsd xmm1,xmm0
    mulsd xmm1,[rbp-24]
    movsd [rbp-80],xmm1           ; t
    ; composantes R,G,B selon secteur, stockees -88,-96... pile 96 :
    ; reutiliser -8 (R), -16 (G), -40 (B) apres usage
    mov rax,[rbp-48]
    cmp rax,0
    je .s0
    cmp rax,1
    je .s1
    cmp rax,2
    je .s2
    cmp rax,3
    je .s3
    cmp rax,4
    je .s4
    ; secteur 5 : R=V G=p B=q
    movsd xmm0,[rbp-24]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-64]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbp-40],xmm0
    jmp .pack
.s0:                              ; V,t,p
    movsd xmm0,[rbp-24]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-80]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-64]
    movsd [rbp-40],xmm0
    jmp .pack
.s1:                              ; q,V,p
    movsd xmm0,[rbp-72]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-24]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-64]
    movsd [rbp-40],xmm0
    jmp .pack
.s2:                              ; p,V,t
    movsd xmm0,[rbp-64]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-24]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-80]
    movsd [rbp-40],xmm0
    jmp .pack
.s3:                              ; p,q,V
    movsd xmm0,[rbp-64]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-72]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-24]
    movsd [rbp-40],xmm0
    jmp .pack
.s4:                              ; t,p,V
    movsd xmm0,[rbp-80]
    movsd [rbp-8],xmm0
    movsd xmm0,[rbp-64]
    movsd [rbp-16],xmm0
    movsd xmm0,[rbp-24]
    movsd [rbp-40],xmm0
.pack:
    movsd xmm0,[rbp-40]           ; B
    addsd xmm0,[rel DxfD05]
    cvttsd2si eax,xmm0
    movsd xmm0,[rbp-16]           ; G
    addsd xmm0,[rel DxfD05]
    cvttsd2si ecx,xmm0
    shl ecx,8
    or eax,ecx
    movsd xmm0,[rbp-8]            ; R
    addsd xmm0,[rel DxfD05]
    cvttsd2si ecx,xmm0
    shl ecx,16
    or eax,ecx
    or eax,0xFF000000
    leave
    ret

; DxfLayerLookup(rsi=nom, rdx=len) -> rax entree work ou 0.
; Entree 64 o : nom[40], len+40, couleur+48, drapeaux+56.
DxfLayerLookup:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rsi
    mov [rbp-16],rdx
    cmp qword [rbx+DX_HASWORK],0
    je .none
    test rsi,rsi
    jz .none
    ; trim
.triml:
    cmp qword [rbp-16],0
    je .none
    mov rax,[rbp-8]
    movzx eax,byte [rax]
    cmp eax,' '
    je .skipl
    cmp eax,9
    jne .trimr
.skipl:
    inc qword [rbp-8]
    dec qword [rbp-16]
    jmp .triml
.trimr:
    cmp qword [rbp-16],0
    je .none
    mov rax,[rbp-8]
    add rax,[rbp-16]
    movzx eax,byte [rax-1]
    cmp eax,' '
    je .skipr
    cmp eax,9
    je .skipr
    cmp eax,13
    jne .go
.skipr:
    dec qword [rbp-16]
    jmp .trimr
.go:
    mov qword [rbp-24],0          ; i
.loop:
    mov rax,[rbp-24]
    cmp rax,[rbx+DX_LAYCOUNT]
    jae .none
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    lea rcx,[rcx+DXF_LAY_OFF]
    mov rax,[rbp-24]
    shl rax,6
    add rcx,rax
    mov [rbp-32],rcx              ; entree
    mov rax,[rbp-16]
    cmp rax,39
    jbe .cmplen
    mov rax,39
.cmplen:
    mov [rbp-40],rax
    cmp qword [rbp-16],39
    ja .cmpbytes
    cmp rax,[rcx+40]
    jne .next
.cmpbytes:
    xor r8d,r8d
.bloop:
    cmp r8,[rbp-40]
    jae .found
    mov rax,[rbp-8]
    movzx eax,byte [rax+r8]
    cmp eax,'a'
    jb .f1
    cmp eax,'z'
    ja .f1
    sub eax,32
.f1:
    mov rcx,[rbp-32]
    movzx ecx,byte [rcx+r8]
    cmp ecx,'a'
    jb .f2
    cmp ecx,'z'
    ja .f2
    sub ecx,32
.f2:
    cmp eax,ecx
    jne .next
    inc r8
    jmp .bloop
.found:
    mov rax,[rbp-32]
    leave
    ret
.next:
    inc qword [rbp-24]
    jmp .loop
.none:
    xor eax,eax
    leave
    ret

; DxfStoreLayer : enregistre le LAYER courant (passe 0 seulement)
DxfStoreLayer:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp qword [rbx+DX_HASWORK],0
    je .done
    cmp qword [rbx+DX_LAYNAMELEN],0
    je .done
    mov rsi,[rbx+DX_LAYNAMEPTR]
    mov rdx,[rbx+DX_LAYNAMELEN]
    call DxfLayerLookup
    test rax,rax
    jnz .update
    cmp qword [rbx+DX_LAYCOUNT],DXF_LAY_MAX
    jae .done
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    lea rcx,[rcx+DXF_LAY_OFF]
    mov rax,[rbx+DX_LAYCOUNT]
    shl rax,6
    add rcx,rax
    mov rax,rcx
    inc qword [rbx+DX_LAYCOUNT]
.update:
    mov [rbp-8],rax
    ; trim nom source
    mov rsi,[rbx+DX_LAYNAMEPTR]
    mov rdx,[rbx+DX_LAYNAMELEN]
.triml:
    test rdx,rdx
    jz .copied
    movzx eax,byte [rsi]
    cmp eax,' '
    je .skipl
    cmp eax,9
    jne .trimr
.skipl:
    inc rsi
    dec rdx
    jmp .triml
.trimr:
    test rdx,rdx
    jz .copied
    movzx eax,byte [rsi+rdx-1]
    cmp eax,' '
    je .skipr
    cmp eax,9
    je .skipr
    cmp eax,13
    jne .copy
.skipr:
    dec rdx
    jmp .trimr
.copy:
    cmp rdx,39
    jbe .lenok
    mov rdx,39
.lenok:
    mov [rbp-16],rsi
    mov [rbp-24],rdx
    xor r8d,r8d
    mov rcx,[rbp-8]
.zero:
    cmp r8,40
    jae .bytes
    mov byte [rcx+r8],0
    inc r8
    jmp .zero
.bytes:
    xor r8d,r8d
.bloop:
    cmp r8,[rbp-24]
    jae .fields
    mov rax,[rbp-16]
    movzx eax,byte [rax+r8]
    mov rcx,[rbp-8]
    mov [rcx+r8],al
    inc r8
    jmp .bloop
.fields:
    mov rcx,[rbp-8]
    mov rax,[rbp-24]
    mov [rcx+40],rax
    mov rax,[rbx+DX_LAYCOLOR]
    mov [rcx+48],rax
    mov rax,[rbx+DX_LAYFLAGS]
    mov [rcx+56],rax
.copied:
.done:
    leave
    ret

; DxfResolveColor(DX_COLSRC 0 entite / 1 polyligne)
; -> eax BGRA, ecx 1 si entite a sauter (invisible/papier/calque off)
DxfResolveColor:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov qword [rbp-8],7           ; couleur calque par defaut
    cmp qword [rbx+DX_COLSRC],0
    jne .poly
    mov rax,[rbx+DX_ECOLOR]
    mov [rbp-16],rax
    mov rax,[rbx+DX_ETRUE]
    mov [rbp-24],rax
    mov rax,[rbx+DX_EVIS]
    mov [rbp-32],rax
    mov rax,[rbx+DX_EPAPER]
    mov [rbp-40],rax
    mov rax,[rbx+DX_ELAYPTR]
    mov [rbp-48],rax
    mov rax,[rbx+DX_ELAYLEN]
    mov [rbp-56],rax
    jmp .check
.poly:
    mov rax,[rbx+DX_POLYCOLOR]
    mov [rbp-16],rax
    mov rax,[rbx+DX_POLYTRUE]
    mov [rbp-24],rax
    mov rax,[rbx+DX_POLYVIS]
    mov [rbp-32],rax
    mov rax,[rbx+DX_POLYPAPER]
    mov [rbp-40],rax
    mov rax,[rbx+DX_POLYLAYPTR]
    mov [rbp-48],rax
    mov rax,[rbx+DX_POLYLAYLEN]
    mov [rbp-56],rax
.check:
    cmp qword [rbp-32],1
    je .skip
    cmp qword [rbp-40],1
    je .skip
    cmp qword [rbp-56],0
    je .color
    mov rsi,[rbp-48]
    mov rdx,[rbp-56]
    call DxfLayerLookup
    test rax,rax
    jz .color
    test qword [rax+56],1         ; gele
    jnz .skip
    mov rax,[rax+48]
    test rax,rax
    js .skip                      ; calque eteint
    mov [rbp-8],rax
.color:
    cmp qword [rbp-24],0
    jl .aci
    mov eax,[rbp-24]              ; true color 0xRRGGBB
    and eax,0x00FFFFFF
    or eax,0xFF000000
    xor ecx,ecx
    leave
    ret
.aci:
    mov rax,[rbp-16]
    cmp rax,256
    jne .aci2
    mov rax,[rbp-8]
.aci2:
    test rax,rax
    jnz .aci3
    mov rax,7
.aci3:
    test rax,rax
    jns .aci4
    neg rax
.aci4:
    cmp rax,255
    jbe .aci5
    mov rax,7
.aci5:
    call DxfAciColor
    xor ecx,ecx
    leave
    ret
.skip:
    mov eax,0xFF000000
    mov ecx,1
    leave
    ret

; DxfAddPoint(xmm0=x, xmm1=y, xmm2=bulge du segment sortant)
DxfAddPoint:
    push rbp
    mov rbp,rsp
    sub rsp,64
    movsd [rbp-8],xmm0
    movsd [rbp-16],xmm1
    movsd [rbp-24],xmm2
    comisd xmm0,xmm0
    jp .done
    comisd xmm1,xmm1
    jp .done
    movsd xmm3,xmm0
    andps xmm3,[rel DxfAbsMask]
    comisd xmm3,[rel DxfMaxCoord]
    ja .done
    movsd xmm3,xmm1
    andps xmm3,[rel DxfAbsMask]
    comisd xmm3,[rel DxfMaxCoord]
    ja .done
    cmp qword [rbx+DX_PTCNT],0
    jne .notfirst
    movsd xmm0,[rbp-8]
    movsd [rbx+DX_FIRSTX],xmm0
    movsd xmm0,[rbp-16]
    movsd [rbx+DX_FIRSTY],xmm0
.notfirst:
    cmp qword [rbx+DX_HASWORK],0
    je .stream
    cmp qword [rbx+DX_PTSTORED],DXF_PTS_MAX
    jae .cap
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    mov rax,[rbx+DX_PTSTORED]
    lea rax,[rax+rax*2]           ; *3 qwords = 24 o
    lea rcx,[rcx+rax*8]
    movsd xmm0,[rbp-8]
    movsd [rcx],xmm0
    movsd xmm0,[rbp-16]
    movsd [rcx+8],xmm0
    movsd xmm0,[rbp-24]
    movsd [rcx+16],xmm0
    inc qword [rbx+DX_PTSTORED]
    jmp .upd
.cap:
    cmp qword [rbx+DX_PTCNT],DXF_PTS_MAX
    jne .upd
    inc qword [rbx+DX_IGNORED]    ; excedent polyligne, une fois
    jmp .upd
.stream:
    cmp qword [rbx+DX_PASS],0
    jne .upd
    movsd xmm0,[rbp-8]
    movsd xmm1,[rbp-16]
    call DxfBBoxPt
    cmp qword [rbx+DX_PREVVALID],0
    je .upd
    movsd xmm0,[rbx+DX_PREVX]
    movsd xmm1,[rbx+DX_PREVY]
    movsd xmm2,[rbp-8]
    movsd xmm3,[rbp-16]
    movsd xmm4,[rbx+DX_PREVBULGE]
    call DxfBBoxBulge
.upd:
    movsd xmm0,[rbp-8]
    movsd [rbx+DX_PREVX],xmm0
    movsd xmm0,[rbp-16]
    movsd [rbx+DX_PREVY],xmm0
    movsd xmm0,[rbp-24]
    movsd [rbx+DX_PREVBULGE],xmm0
    mov qword [rbx+DX_PREVVALID],1
    inc qword [rbx+DX_PTCNT]
.done:
    leave
    ret

; DxfCommitPending : sommet LWPOLYLINE en attente -> DxfAddPoint
DxfCommitPending:
    push rbp
    mov rbp,rsp
    sub rsp,32
    cmp qword [rbx+DX_PENDVALID],2
    jne .done
    mov qword [rbx+DX_PENDVALID],0
    movsd xmm0,[rbx+DX_PENDX]
    movsd xmm1,[rbx+DX_PENDY]
    movsd xmm2,[rbx+DX_PENDBULGE]
    call DxfAddPoint
.done:
    leave
    ret

; DxfArcSweepDeg(xmm0=debut deg, xmm1=fin deg)
; -> xmm0 debut rad, xmm1 balayage rad CCW dans (0,2pi]
DxfArcSweepDeg:
    movsd xmm2,xmm1
    subsd xmm2,xmm0               ; diff
    movsd xmm3,xmm2
    divsd xmm3,[rel DxfD360]
    roundsd xmm3,xmm3,1           ; floor
    mulsd xmm3,[rel DxfD360]
    subsd xmm2,xmm3
    xorpd xmm3,xmm3
    comisd xmm2,xmm3
    ja .pos
    addsd xmm2,[rel DxfD360]
.pos:
    mulsd xmm0,[rel DxfDeg2Rad]
    movsd xmm1,xmm2
    mulsd xmm1,[rel DxfDeg2Rad]
    ret

section .data
align 8
DxfD01:     dq 0.1
DxfGlyphRad:    dq 0.52
DxfD055:    dq 0.55
section .text

; DxfTextCharAt(edi=index brut) -> eax octet ou -1 (chunks DX_CHUNK0)
DxfTextCharAt:
    xor ecx,ecx                   ; chunk
    movsxd rdi,edi
.loop:
    cmp rcx,[rbx+DX_CHUNKS]
    jae .none
    lea rax,[rbx+DX_CHUNK0]       ; paires (ptr,len) entrelacees
    mov r8,rcx
    shl r8,4
    mov rdx,[rax+r8+8]
    cmp rdi,rdx
    jb .hit
    sub rdi,rdx
    inc rcx
    jmp .loop
.hit:
    lea rax,[rbx+DX_CHUNK0]
    mov r8,rcx
    shl r8,4
    mov rax,[rax+r8]
    movzx eax,byte [rax+rdi]
    ret
.none:
    mov eax,-1
    ret

; DxfTextTotal -> rax longueur brute totale des chunks (plafond 16384)
DxfTextTotal:
    xor eax,eax
    xor ecx,ecx
.loop:
    cmp rcx,[rbx+DX_CHUNKS]
    jae .done
    lea rdx,[rbx+DX_CHUNK0]
    mov r8,rcx
    shl r8,4
    add rax,[rdx+r8+8]
    inc rcx
    jmp .loop
.done:
    cmp rax,16384
    jbe .ret
    mov rax,16384
.ret:
    ret

; DxfTextAlign : metriques + offsets d'alignement + angle/cos/sin
; DX_TXTW/DX_TXTH/DX_TXTOFFX/DX_TXTOFFY, DX_TMP0 angle, TMP1 cos,
; TMP2 sin, TMP3 lignes. Suppose DX_H/DX_WF deja normalises par flush.
DxfTextAlign:
    push rbp
    mov rbp,rsp
    sub rsp,128
    call DxfTextTotal
    mov [rbp-8],rax               ; total
    mov qword [rbp-16],0          ; i
    mov qword [rbp-24],0          ; caracteres ligne courante
    mov qword [rbp-32],0          ; max ligne
    mov qword [rbp-40],1          ; lignes
.loop:
    mov rax,[rbp-16]
    cmp rax,[rbp-8]
    jae .metrics
    mov edi,eax
    call DxfTextCharAt
    cmp eax,-1
    je .metrics
    cmp eax,'{'
    je .skip1
    cmp eax,'}'
    je .skip1
    cmp eax,92
    je .backslash
    cmp eax,'%'
    je .percent
    cmp eax,10
    je .newline
    cmp eax,13
    je .cr
    cmp eax,32
    jb .skip1
    cmp eax,128
    jb .count
    cmp eax,192
    jb .skip1                     ; continuation UTF-8
.count:
    inc qword [rbp-24]
.skip1:
    inc qword [rbp-16]
    jmp .loop
.cr:
    mov rax,[rbp-16]
    inc rax
    cmp rax,[rbp-8]
    jae .newline
    mov edi,eax
    call DxfTextCharAt
    cmp eax,10
    jne .newline
    inc qword [rbp-16]
.newline:
    mov rax,[rbp-24]
    cmp rax,[rbp-32]
    jbe .nl2
    mov [rbp-32],rax
.nl2:
    mov qword [rbp-24],0
    inc qword [rbp-40]
    inc qword [rbp-16]
    jmp .loop
.percent:
    mov rax,[rbp-16]
    inc rax
    cmp rax,[rbp-8]
    jae .count
    mov edi,eax
    call DxfTextCharAt
    cmp eax,'%'
    jne .count
    inc qword [rbp-24]
    add qword [rbp-16],3
    jmp .loop
.backslash:
    mov rax,[rbp-16]
    inc rax
    cmp rax,[rbp-8]
    jae .skip1
    mov edi,eax
    call DxfTextCharAt
    cmp eax,'P'
    je .bsnewline
    cmp eax,'~'
    je .bscount
    cmp eax,92
    je .bscount
    cmp eax,'{'
    je .bscount
    cmp eax,'}'
    je .bscount
    cmp eax,'U'
    je .bsunicode
    ; code \x...; : sauter jusqu'a ';' (40 max), sinon 2 caracteres
    mov qword [rbp-48],0
.bsskip:
    cmp qword [rbp-48],40
    jae .bsskipdone
    mov rax,[rbp-16]
    add rax,[rbp-48]
    add rax,2
    cmp rax,[rbp-8]
    jae .bsskipdone
    mov edi,eax
    call DxfTextCharAt
    inc qword [rbp-48]
    cmp eax,';'
    jne .bsskip
    mov rax,[rbp-48]
    add rax,2
    add [rbp-16],rax
    jmp .loop
.bsskipdone:
    add qword [rbp-16],2
    jmp .loop
.bsnewline:
    add qword [rbp-16],1
    jmp .newline
.bscount:
    inc qword [rbp-24]
    add qword [rbp-16],2
    jmp .loop
.bsunicode:
    add qword [rbp-16],7          ; \U+XXXX
    jmp .loop
.metrics:
    mov rax,[rbp-24]
    cmp rax,[rbp-32]
    jbe .m2
    mov [rbp-32],rax
.m2:
    mov rax,[rbp-40]
    mov [rbx+DX_TMP3],rax
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rel DxfLineH]
    movsd [rbx+DX_TXTH],xmm0
    mov rax,[rbp-32]
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rel DxfCharW]
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rbx+DX_WF]
    movsd [rbx+DX_TXTW],xmm0
    xorpd xmm0,xmm0
    movsd [rbx+DX_TXTOFFX],xmm0
    movsd [rbx+DX_TXTOFFY],xmm0
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    je .mtextalign
    ; TEXT 72/73
    mov rax,[rbx+DX_HALIGN]
    cmp rax,1
    je .thcenter
    cmp rax,4
    je .thcenter
    cmp rax,2
    je .thright
    jmp .tvalign
.thcenter:
    movsd xmm0,[rbx+DX_TXTW]
    divsd xmm0,[rel DxfD2]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFX],xmm0
    jmp .tvalign
.thright:
    movsd xmm0,[rbx+DX_TXTW]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFX],xmm0
.tvalign:
    mov rax,[rbx+DX_VALIGN]
    cmp rax,2
    je .tvmid
    cmp rax,3
    je .tvtop
    jmp .angle
.tvmid:
    movsd xmm0,[rbx+DX_H]
    divsd xmm0,[rel DxfD2]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFY],xmm0
    jmp .angle
.tvtop:
    movsd xmm0,[rbx+DX_H]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFY],xmm0
    jmp .angle
.mtextalign:
    mov rax,[rbx+DX_HALIGN]       ; attache 71 stockee dans HALIGN
    cmp rax,1
    jge .ma1
    mov rax,1
.ma1:
    cmp rax,9
    jle .ma2
    mov rax,9
.ma2:
    dec rax
    xor edx,edx
    mov ecx,3
    div ecx                       ; eax ligne 0..2, edx colonne 0..2
    mov [rbp-56],rax
    mov [rbp-64],rdx
    movsd xmm0,[rbx+DX_TWIDTH]
    comisd xmm0,[rel DxfD0]
    ja .mawidth
    movsd xmm0,[rbx+DX_TXTW]
.mawidth:
    movsd [rbp-72],xmm0
    cmp qword [rbp-64],1
    je .macenter
    cmp qword [rbp-64],2
    je .maright
    jmp .marow
.macenter:
    movsd xmm0,[rbp-72]
    divsd xmm0,[rel DxfD2]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFX],xmm0
    jmp .marow
.maright:
    movsd xmm0,[rbp-72]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFX],xmm0
.marow:
    cmp qword [rbp-56],0
    je .matop
    cmp qword [rbp-56],1
    je .mamid
    jmp .angle
.matop:
    movsd xmm0,[rbx+DX_H]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFY],xmm0
    jmp .angle
.mamid:
    movsd xmm0,[rbx+DX_H]
    divsd xmm0,[rel DxfD2]
    xorps xmm0,[rel DxfSignMask]
    movsd [rbx+DX_TXTOFFY],xmm0
.angle:
    cmp qword [rbx+DX_ROTSET],0
    je .angdir
    movsd xmm0,[rbx+DX_ROT]
    mulsd xmm0,[rel DxfDeg2Rad]
    jmp .angsincos
.angdir:
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    jne .angzero
    mov rax,[rbx+DX_HAS]
    and rax,12
    cmp rax,12
    jne .angzero
    movsd xmm0,[rbx+DX_Y2]
    movsd xmm1,[rbx+DX_X2]
    call DxfAtan2
    jmp .angsincos
.angzero:
    xorpd xmm0,xmm0
.angsincos:
    movsd [rbx+DX_TMP0],xmm0
    call DxfSinCos
    movsd [rbx+DX_TMP2],xmm0      ; sin
    movsd [rbx+DX_TMP1],xmm1      ; cos
    leave
    ret

; DxfTextBBox : bbox des 4 coins du bloc texte (passe 0)
DxfTextBBox:
    push rbp
    mov rbp,rsp
    sub rsp,128
    call DxfTextAlign
    movsd xmm0,[rbx+DX_TXTOFFX]
    movsd [rbp-8],xmm0            ; u0
    addsd xmm0,[rbx+DX_TXTW]
    movsd [rbp-16],xmm0           ; u1
    movsd xmm0,[rbx+DX_TXTOFFY]
    addsd xmm0,[rbx+DX_H]
    movsd [rbp-24],xmm0           ; v1 haut
    mov rax,[rbx+DX_TMP3]
    dec rax
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rel DxfLineH]
    movsd xmm1,[rbx+DX_TXTOFFY]
    subsd xmm1,xmm0
    movsd [rbp-32],xmm1           ; v0 bas
    mov qword [rbp-40],0          ; coin 0..3
.loop:
    cmp qword [rbp-40],4
    jae .done
    mov rax,[rbp-40]
    test rax,1
    jz .u0
    movsd xmm2,[rbp-16]
    jmp .vsel
.u0:
    movsd xmm2,[rbp-8]
.vsel:
    test rax,2
    jz .v0
    movsd xmm3,[rbp-24]
    jmp .pt
.v0:
    movsd xmm3,[rbp-32]
.pt:
    ; wx = x1 + u*cos - v*sin ; wy = y1 + u*sin + v*cos
    movsd xmm0,xmm2
    mulsd xmm0,[rbx+DX_TMP1]
    movsd xmm1,xmm3
    mulsd xmm1,[rbx+DX_TMP2]
    subsd xmm0,xmm1
    addsd xmm0,[rbx+DX_X1]
    movsd xmm1,xmm2
    mulsd xmm1,[rbx+DX_TMP2]
    movsd xmm4,xmm3
    mulsd xmm4,[rbx+DX_TMP1]
    addsd xmm1,xmm4
    addsd xmm1,[rbx+DX_Y1]
    call DxfBBoxPt
    inc qword [rbp-40]
    jmp .loop
.done:
    leave
    ret

; DxfDrawText(edx=couleur) : police 3x5, disques par pixel de glyphe
DxfDrawText:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rdx               ; couleur
    call DxfTextAlign
    call DxfTextTotal
    mov [rbp-16],rax              ; total
    mov rcx,[rbx+DX_INFO]
    mov rdx,rax
    shr rdx,2
    add rdx,256
    call BudgetCharge
    test eax,eax
    jnz .budgetok
    mov qword [rbx+DX_BUDGETERR],1
    jmp .done
.budgetok:
    movsd xmm0,[rel DxfCharW]
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rbx+DX_WF]
    movsd [rbp-24],xmm0           ; avance caractere
    movsd xmm0,[rel DxfGlyphW]
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rbx+DX_WF]
    movsd [rbp-32],xmm0           ; largeur glyphe
    divsd xmm0,[rel DxfD3]
    movsd [rbp-40],xmm0           ; pixel glyphe x
    movsd xmm0,[rbx+DX_H]
    divsd xmm0,[rel DxfD5]
    movsd [rbp-48],xmm0           ; pixel glyphe y
    movsd xmm0,[rbp-40]
    comisd xmm0,[rbp-48]
    jbe .rad
    movsd xmm0,[rbp-48]
.rad:
    mulsd xmm0,[rbx+DX_SCALE]
    mulsd xmm0,[rel DxfGlyphRad]
    comisd xmm0,[rel DxfD055]
    jae .rad2
    movsd xmm0,[rel DxfD055]
.rad2:
    movsd [rbp-56],xmm0           ; rayon disque px
    mov qword [rbp-64],0          ; i brut
    mov qword [rbp-72],0          ; colonne plume
    mov qword [rbp-80],0          ; ligne
    mov qword [rbp-88],0          ; caracteres dessines
.loop:
    mov rax,[rbp-64]
    cmp rax,[rbp-16]
    jae .done
    cmp qword [rbp-88],1024
    jae .done
    mov edi,eax
    call DxfTextCharAt
    cmp eax,-1
    je .done
    cmp eax,'{'
    je .skip1
    cmp eax,'}'
    je .skip1
    cmp eax,92
    je .backslash
    cmp eax,'%'
    je .percent
    cmp eax,10
    je .newline
    cmp eax,13
    je .cr
    cmp eax,32
    jb .skip1
    cmp eax,128
    jb .draw
    cmp eax,192
    jb .skip1
    mov eax,'?'
.draw:
    mov [rbp-96],rax              ; caractere
    inc qword [rbp-64]
    jmp .glyph
.skip1:
    inc qword [rbp-64]
    jmp .loop
.cr:
    mov rax,[rbp-64]
    inc rax
    cmp rax,[rbp-16]
    jae .newline
    mov edi,eax
    call DxfTextCharAt
    cmp eax,10
    jne .newline
    inc qword [rbp-64]
.newline:
    mov qword [rbp-72],0
    inc qword [rbp-80]
    inc qword [rbp-64]
    jmp .loop
.percent:
    mov rax,[rbp-64]
    inc rax
    cmp rax,[rbp-16]
    jae .drawpct
    mov edi,eax
    call DxfTextCharAt
    cmp eax,'%'
    jne .drawpct
    mov rax,[rbp-64]
    add rax,2
    cmp rax,[rbp-16]
    jae .pctend
    mov edi,eax
    call DxfTextCharAt
    cmp eax,'d'
    je .pctdeg
    cmp eax,'D'
    je .pctdeg
    cmp eax,'p'
    je .pctplus
    cmp eax,'P'
    je .pctplus
    cmp eax,'c'
    je .pctdia
    cmp eax,'C'
    je .pctdia
    mov [rbp-96],rax
    jmp .pctdraw
.pctdeg:
    mov qword [rbp-96],176
    jmp .pctdraw
.pctplus:
    mov qword [rbp-96],'+'
    jmp .pctdraw
.pctdia:
    mov qword [rbp-96],'O'
.pctdraw:
    add qword [rbp-64],3
    jmp .glyph
.pctend:
    add qword [rbp-64],2
    jmp .loop
.drawpct:
    mov qword [rbp-96],'%'
    inc qword [rbp-64]
    jmp .glyph
.backslash:
    mov rax,[rbp-64]
    inc rax
    cmp rax,[rbp-16]
    jae .skip1
    mov edi,eax
    call DxfTextCharAt
    cmp eax,'P'
    je .bsnewline
    cmp eax,'~'
    je .bsspace
    cmp eax,92
    je .bschar
    cmp eax,'{'
    je .bschar
    cmp eax,'}'
    je .bschar
    cmp eax,'U'
    je .bsunicode
    mov qword [rbp-104],0
.bsskip:
    cmp qword [rbp-104],40
    jae .bsskipdone
    mov rax,[rbp-64]
    add rax,[rbp-104]
    add rax,2
    cmp rax,[rbp-16]
    jae .bsskipdone
    mov edi,eax
    call DxfTextCharAt
    inc qword [rbp-104]
    cmp eax,';'
    jne .bsskip
    mov rax,[rbp-104]
    add rax,2
    add [rbp-64],rax
    jmp .loop
.bsskipdone:
    add qword [rbp-64],2
    jmp .loop
.bsnewline:
    inc qword [rbp-64]
    jmp .newline
.bsspace:
    mov qword [rbp-96],' '
    add qword [rbp-64],2
    jmp .glyph
.bschar:
    mov [rbp-96],rax
    add qword [rbp-64],2
    jmp .glyph
.bsunicode:
    add qword [rbp-64],7
    jmp .loop
.glyph:
    mov rax,[rbp-96]
    cmp rax,176
    je .degpat
    cmp rax,32
    jb .quest
    cmp rax,126
    ja .quest
    lea rcx,[rel DxfFont]
    sub rax,32
    movzx eax,word [rcx+rax*2]
    jmp .bits
.degpat:
    mov eax,0x2A80
    jmp .bits
.quest:
    lea rcx,[rel DxfFont]
    movzx eax,word [rcx+('?'-32)*2]
.bits:
    mov [rbp-104],rax             ; bits glyphe
    mov qword [rbp-112],0         ; ligne glyphe
.rowloop:
    cmp qword [rbp-112],5
    jae .glyphdone
    mov qword [rbp-120],0         ; colonne glyphe
.colloop:
    cmp qword [rbp-120],3
    jae .rowdone
    mov rax,[rbp-112]
    lea rax,[rax+rax*2]
    add rax,[rbp-120]
    mov ecx,14
    sub ecx,eax
    mov eax,1
    shl eax,cl
    test rax,[rbp-104]
    jz .colnext
    ; u = offx + plume*avance + (col+0.5)*pixX
    mov rax,[rbp-72]
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbp-24]
    addsd xmm0,[rbx+DX_TXTOFFX]
    mov rax,[rbp-120]
    cvtsi2sd xmm1,rax
    addsd xmm1,[rel DxfD05]
    mulsd xmm1,[rbp-40]
    addsd xmm0,xmm1
    movsd [rbp-128],xmm0          ; u
    ; v = offy - ligne*h*1.2 + (4-row+0.5)*pixY
    mov rax,[rbp-80]
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbx+DX_H]
    mulsd xmm0,[rel DxfLineH]
    movsd xmm1,[rbx+DX_TXTOFFY]
    subsd xmm1,xmm0
    mov rax,4
    sub rax,[rbp-112]
    cvtsi2sd xmm0,rax
    addsd xmm0,[rel DxfD05]
    mulsd xmm0,[rbp-48]
    addsd xmm1,xmm0
    movsd [rbp-136],xmm1          ; v
    ; monde puis device
    movsd xmm0,[rbp-128]
    mulsd xmm0,[rbx+DX_TMP1]
    movsd xmm1,[rbp-136]
    mulsd xmm1,[rbx+DX_TMP2]
    subsd xmm0,xmm1
    addsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbp-128]
    mulsd xmm1,[rbx+DX_TMP2]
    movsd xmm2,[rbp-136]
    mulsd xmm2,[rbx+DX_TMP1]
    addsd xmm1,xmm2
    addsd xmm1,[rbx+DX_Y1]
    call DxfTransform
    movsd xmm2,[rbp-56]
    mov rdx,[rbp-8]
    call DxfFillDiscDev
.colnext:
    inc qword [rbp-120]
    jmp .colloop
.rowdone:
    inc qword [rbp-112]
    jmp .rowloop
.glyphdone:
    inc qword [rbp-72]
    inc qword [rbp-88]
    jmp .loop
.done:
    leave
    ret

; DxfFlushPolyline(edi=source couleur 0 entite LWPOLYLINE / 1 POLYLINE)
; La fermeture vient de DX_EFLAGS bit0 (source 0) ou DX_POLYCLOSED.
DxfFlushPolyline:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rdi
    cmp qword [rbx+DX_PTCNT],0
    je .done
    mov rax,rdi
    mov [rbx+DX_COLSRC],rax
    call DxfResolveColor
    test ecx,ecx
    jnz .skip
    mov [rbp-16],rax              ; couleur
    cmp qword [rbp-8],0
    jne .closedpoly
    mov rax,[rbx+DX_EFLAGS]
    and rax,1
    mov [rbp-24],rax
    jmp .pass
.closedpoly:
    mov rax,[rbx+DX_POLYCLOSED]
    mov [rbp-24],rax
.pass:
    cmp qword [rbx+DX_PASS],0
    jne .draw
    ; passe 0 : bbox depuis les points stockes (sans work, deja streamee)
    cmp qword [rbx+DX_HASWORK],0
    je .count
    mov qword [rbp-32],0          ; i
.bbloop:
    mov rax,[rbp-32]
    cmp rax,[rbx+DX_PTSTORED]
    jae .bbclose
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    lea rax,[rax+rax*2]
    lea rcx,[rcx+rax*8]
    mov [rbp-40],rcx
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    call DxfBBoxPt
    cmp qword [rbp-32],0
    je .bbnext
    mov rcx,[rbp-40]
    movsd xmm2,[rcx]
    movsd xmm3,[rcx+8]
    mov rcx,[rbp-40]
    sub rcx,24
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    movsd xmm4,[rcx+16]
    call DxfBBoxBulge
.bbnext:
    inc qword [rbp-32]
    jmp .bbloop
.bbclose:
    cmp qword [rbp-24],0
    je .count
    cmp qword [rbx+DX_PTSTORED],2
    jb .count
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    mov rax,[rbx+DX_PTSTORED]
    dec rax
    lea rax,[rax+rax*2]
    lea rcx,[rcx+rax*8]
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    movsd xmm4,[rcx+16]
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    movsd xmm2,[rcx]
    movsd xmm3,[rcx+8]
    call DxfBBoxBulge
    jmp .count
.draw:
    cmp qword [rbx+DX_PTSTORED],1
    jne .segs
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    call DxfTransform
    movsd xmm2,[rel DxfD2]
    mov rdx,[rbp-16]
    call DxfFillDiscDev
    jmp .count
.segs:
    mov qword [rbp-32],1
.drawloop:
    mov rax,[rbp-32]
    cmp rax,[rbx+DX_PTSTORED]
    jae .drawclose
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    lea rax,[rax+rax*2]
    lea rcx,[rcx+rax*8]
    movsd xmm2,[rcx]
    movsd xmm3,[rcx+8]
    sub rcx,24
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    movsd xmm4,[rcx+16]
    mov rdx,[rbp-16]
    call DxfDrawBulgeWorld
    inc qword [rbp-32]
    jmp .drawloop
.drawclose:
    cmp qword [rbp-24],0
    je .count
    cmp qword [rbx+DX_PTSTORED],2
    jb .count
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    mov rax,[rbx+DX_PTSTORED]
    dec rax
    lea rax,[rax+rax*2]
    lea rcx,[rcx+rax*8]
    movsd xmm0,[rcx]
    movsd xmm1,[rcx+8]
    movsd xmm4,[rcx+16]
    mov rcx,[rbx+DX_INFO]
    mov rcx,[rcx+INF_WORKPTR]
    movsd xmm2,[rcx]
    movsd xmm3,[rcx+8]
    mov rdx,[rbp-16]
    call DxfDrawBulgeWorld
.count:
    inc qword [rbx+DX_DRAWN]
    leave
    ret
.skip:
    inc qword [rbx+DX_IGNORED]
.done:
    leave
    ret

; DxfFlushEntity : termine l'entite courante (bbox passe 0, dessin 1)
DxfFlushEntity:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov rax,[rbx+DX_ENT]
    mov [rbp-8],rax
    test rax,rax
    jz .done
    cmp rax,DXE_LAYER
    je .layer
    cmp rax,DXE_POLY
    je .polyhead
    cmp rax,DXE_VERTEX
    je .vertex
    cmp rax,DXE_SEQEND
    je .seqend
    cmp rax,DXE_UNKNOWN
    je .unknown
    cmp rax,DXE_LWPOLY
    je .lwpoly
    ; LINE/CIRCLE/ARC/POINT/TEXT/MTEXT
    mov qword [rbx+DX_COLSRC],0
    call DxfResolveColor
    test ecx,ecx
    jnz .skip
    mov [rbp-16],rax              ; couleur
    mov rax,[rbp-8]
    cmp rax,DXE_LINE
    je .vline
    cmp rax,DXE_CIRCLE
    je .vcircle
    cmp rax,DXE_ARC
    je .varc
    cmp rax,DXE_POINT
    je .vpoint
    ; TEXT/MTEXT
    mov rax,[rbx+DX_HAS]
    and rax,3
    cmp rax,3
    jne .skip
    cmp qword [rbx+DX_CHUNKS],0
    je .skip
    movsd xmm0,[rbx+DX_H]
    comisd xmm0,[rel DxfD0]
    ja .hok
    movsd xmm0,[rel DxfD1]
    movsd [rbx+DX_H],xmm0
.hok:
    movsd xmm0,[rbx+DX_WF]
    comisd xmm0,[rel DxfD0]
    ja .wf1
    movsd xmm0,[rel DxfD1]
    movsd [rbx+DX_WF],xmm0
.wf1:
    comisd xmm0,[rel DxfD01]
    jae .wf2
    movsd xmm0,[rel DxfD01]
    movsd [rbx+DX_WF],xmm0
.wf2:
    movsd xmm0,[rel DxfD10]
    comisd xmm0,[rbx+DX_WF]
    jae .textgo
    movsd [rbx+DX_WF],xmm0
.textgo:
    cmp qword [rbx+DX_PASS],0
    jne .textdraw
    call DxfTextBBox
    jmp .count
.textdraw:
    mov rdx,[rbp-16]
    call DxfDrawText
    jmp .count
.vline:
    mov rax,[rbx+DX_HAS]
    and rax,15
    cmp rax,15
    jne .skip
    cmp qword [rbx+DX_PASS],0
    jne .linedraw
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    call DxfBBoxPt
    movsd xmm0,[rbx+DX_X2]
    movsd xmm1,[rbx+DX_Y2]
    call DxfBBoxPt
    jmp .count
.linedraw:
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    movsd xmm2,[rbx+DX_X2]
    movsd xmm3,[rbx+DX_Y2]
    mov rdx,[rbp-16]
    call DxfDrawSegWorld
    jmp .count
.vpoint:
    mov rax,[rbx+DX_HAS]
    and rax,3
    cmp rax,3
    jne .skip
    cmp qword [rbx+DX_PASS],0
    jne .pointdraw
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    call DxfBBoxPt
    jmp .count
.pointdraw:
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    call DxfTransform
    movsd xmm2,[rel DxfD2]
    mov rdx,[rbp-16]
    call DxfFillDiscDev
    jmp .count
.vcircle:
    mov rax,[rbx+DX_HAS]
    and rax,19                    ; x1,y1,r
    cmp rax,19
    jne .skip
    movsd xmm0,[rbx+DX_R]
    comisd xmm0,[rel DxfD0]
    jbe .skip
    cmp qword [rbx+DX_PASS],0
    jne .circledraw
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    movsd xmm2,[rbx+DX_R]
    xorpd xmm3,xmm3
    movsd xmm4,[rel DxfTwoPi]
    call DxfBBoxArcRad
    jmp .count
.circledraw:
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    movsd xmm2,[rbx+DX_R]
    xorpd xmm3,xmm3
    movsd xmm4,[rel DxfTwoPi]
    mov rdx,[rbp-16]
    call DxfDrawArcRad
    jmp .count
.varc:
    mov rax,[rbx+DX_HAS]
    and rax,115                   ; x1,y1,r,a1,a2
    cmp rax,115
    jne .skip
    movsd xmm0,[rbx+DX_R]
    comisd xmm0,[rel DxfD0]
    jbe .skip
    movsd xmm0,[rbx+DX_A1]
    movsd xmm1,[rbx+DX_A2]
    call DxfArcSweepDeg
    movsd [rbp-24],xmm0           ; debut rad
    movsd [rbp-32],xmm1           ; balayage rad
    cmp qword [rbx+DX_PASS],0
    jne .arcdraw
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    movsd xmm2,[rbx+DX_R]
    movsd xmm3,[rbp-24]
    movsd xmm4,[rbp-32]
    call DxfBBoxArcRad
    jmp .count
.arcdraw:
    movsd xmm0,[rbx+DX_X1]
    movsd xmm1,[rbx+DX_Y1]
    movsd xmm2,[rbx+DX_R]
    movsd xmm3,[rbp-24]
    movsd xmm4,[rbp-32]
    mov rdx,[rbp-16]
    call DxfDrawArcRad
    jmp .count
.count:
    inc qword [rbx+DX_DRAWN]
    leave
    ret
.skip:
    inc qword [rbx+DX_IGNORED]
    leave
    ret
.layer:
    cmp qword [rbx+DX_PASS],0
    jne .done
    call DxfStoreLayer
    leave
    ret
.polyhead:
    mov rax,[rbx+DX_ECOLOR]
    mov [rbx+DX_POLYCOLOR],rax
    mov rax,[rbx+DX_ETRUE]
    mov [rbx+DX_POLYTRUE],rax
    mov rax,[rbx+DX_EVIS]
    mov [rbx+DX_POLYVIS],rax
    mov rax,[rbx+DX_EPAPER]
    mov [rbx+DX_POLYPAPER],rax
    mov rax,[rbx+DX_ELAYPTR]
    mov [rbx+DX_POLYLAYPTR],rax
    mov rax,[rbx+DX_ELAYLEN]
    mov [rbx+DX_POLYLAYLEN],rax
    mov rax,[rbx+DX_EFLAGS]
    and rax,1
    mov [rbx+DX_POLYCLOSED],rax
    leave
    ret
.vertex:
    cmp qword [rbx+DX_POLYACT],0
    je .done
    test qword [rbx+DX_VFLAGS],128
    jnz .done                     ; sommet polyface : ignore
    mov rax,[rbx+DX_HAS]
    and rax,3
    cmp rax,3
    jne .done
    movsd xmm0,[rbx+DX_VX]
    movsd xmm1,[rbx+DX_VY]
    movsd xmm2,[rbx+DX_VBULGE]
    call DxfAddPoint
    leave
    ret
.seqend:
    cmp qword [rbx+DX_POLYACT],0
    je .done
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
    leave
    ret
.unknown:
    cmp qword [rbx+DX_SEC],DXS_ENTITIES
    jne .done
    inc qword [rbx+DX_IGNORED]
    leave
    ret
.lwpoly:
    call DxfCommitPending
    xor edi,edi
    call DxfFlushPolyline
    leave
    ret
.done:
    leave
    ret

; DxfResetEntity : valeurs par defaut de l'entite courante (feuille)
DxfResetEntity:
    mov qword [rbx+DX_ENT],DXE_NONE
    mov qword [rbx+DX_ECOLOR],256
    mov qword [rbx+DX_ETRUE],-1
    mov qword [rbx+DX_EFLAGS],0
    mov qword [rbx+DX_EVIS],0
    mov qword [rbx+DX_EPAPER],0
    mov qword [rbx+DX_ELAYPTR],0
    mov qword [rbx+DX_ELAYLEN],0
    xorpd xmm0,xmm0
    movsd [rbx+DX_X1],xmm0
    movsd [rbx+DX_Y1],xmm0
    movsd [rbx+DX_X2],xmm0
    movsd [rbx+DX_Y2],xmm0
    movsd [rbx+DX_R],xmm0
    movsd [rbx+DX_A1],xmm0
    movsd [rbx+DX_A2],xmm0
    movsd [rbx+DX_H],xmm0
    movsd [rbx+DX_ROT],xmm0
    movsd xmm0,[rel DxfD1]
    movsd [rbx+DX_WF],xmm0
    mov qword [rbx+DX_HAS],0
    mov qword [rbx+DX_HALIGN],0
    mov qword [rbx+DX_VALIGN],0
    xorpd xmm0,xmm0
    movsd [rbx+DX_TWIDTH],xmm0
    mov qword [rbx+DX_ROTSET],0
    mov qword [rbx+DX_CHUNKS],0
    mov qword [rbx+DX_PENDVALID],0
    movsd [rbx+DX_VX],xmm0
    movsd [rbx+DX_VY],xmm0
    movsd [rbx+DX_VBULGE],xmm0
    mov qword [rbx+DX_VFLAGS],0
    mov qword [rbx+DX_LAYNAMEPTR],0
    mov qword [rbx+DX_LAYNAMELEN],0
    mov qword [rbx+DX_LAYCOLOR],7
    mov qword [rbx+DX_LAYFLAGS],0
    ret

; DxfResetPoints (feuille)
DxfResetPoints:
    mov qword [rbx+DX_PTCNT],0
    mov qword [rbx+DX_PTSTORED],0
    mov qword [rbx+DX_PREVVALID],0
    mov qword [rbx+DX_PENDVALID],0
    ret

; DxfStartEntity : nom dans la valeur courante, section courante.
; L'entite precedente a deja ete flush par l'appelant.
DxfStartEntity:
    push rbp
    mov rbp,rsp
    sub rsp,64
    call DxfResetEntity
    cmp qword [rbx+DX_SEC],DXS_TABLES
    je .tables
    cmp qword [rbx+DX_SEC],DXS_ENTITIES
    jne .done
    lea rsi,[rel DxfStrVertex]
    call DxfStrEq
    test eax,eax
    jnz .vertex
    lea rsi,[rel DxfStrSeqend]
    call DxfStrEq
    test eax,eax
    jnz .seqend
    ; toute autre entite termine une polyligne sans SEQEND
    cmp qword [rbx+DX_POLYACT],0
    je .dispatch
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
.dispatch:
    lea rsi,[rel DxfStrLine]
    call DxfStrEq
    test eax,eax
    jnz .line
    lea rsi,[rel DxfStrCircle]
    call DxfStrEq
    test eax,eax
    jnz .circle
    lea rsi,[rel DxfStrArc]
    call DxfStrEq
    test eax,eax
    jnz .arc
    lea rsi,[rel DxfStrPoint]
    call DxfStrEq
    test eax,eax
    jnz .point
    lea rsi,[rel DxfStrLwpoly]
    call DxfStrEq
    test eax,eax
    jnz .lwpoly
    lea rsi,[rel DxfStrPoly]
    call DxfStrEq
    test eax,eax
    jnz .poly
    lea rsi,[rel DxfStrMtext]
    call DxfStrEq
    test eax,eax
    jnz .mtext
    lea rsi,[rel DxfStrText]
    call DxfStrEq
    test eax,eax
    jnz .text
    mov qword [rbx+DX_ENT],DXE_UNKNOWN
    jmp .done
.tables:
    lea rsi,[rel DxfStrLayer]
    call DxfStrEq
    test eax,eax
    jz .done
    mov qword [rbx+DX_ENT],DXE_LAYER
    jmp .done
.vertex:
    mov qword [rbx+DX_ENT],DXE_VERTEX
    jmp .done
.seqend:
    mov qword [rbx+DX_ENT],DXE_SEQEND
    jmp .done
.line:
    mov qword [rbx+DX_ENT],DXE_LINE
    jmp .done
.circle:
    mov qword [rbx+DX_ENT],DXE_CIRCLE
    jmp .done
.arc:
    mov qword [rbx+DX_ENT],DXE_ARC
    jmp .done
.point:
    mov qword [rbx+DX_ENT],DXE_POINT
    jmp .done
.lwpoly:
    call DxfResetPoints
    mov qword [rbx+DX_ENT],DXE_LWPOLY
    jmp .done
.poly:
    call DxfResetPoints
    mov qword [rbx+DX_POLYACT],1
    mov qword [rbx+DX_ENT],DXE_POLY
    jmp .done
.mtext:
    mov qword [rbx+DX_ENT],DXE_MTEXT
    mov qword [rbx+DX_HALIGN],1   ; attache defaut haut-gauche
    jmp .done
.text:
    mov qword [rbx+DX_ENT],DXE_TEXT
.done:
    leave
    ret

; DxfField : paire code!=0 courante
DxfField:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp qword [rbx+DX_SEC],DXS_EXPECT
    je .secname
    cmp qword [rbx+DX_SEC],DXS_HEADER
    je .header
    cmp qword [rbx+DX_ENT],DXE_LAYER
    je .layer
    cmp qword [rbx+DX_ENT],DXE_NONE
    je .done
    cmp qword [rbx+DX_ENT],DXE_UNKNOWN
    je .done
    cmp qword [rbx+DX_ENT],DXE_SEQEND
    je .done
    ; champs communs
    mov rax,[rbx+DX_CODE]
    cmp rax,8
    je .flayer
    cmp rax,62
    je .fcolor
    cmp rax,420
    je .ftrue
    cmp rax,60
    je .fvis
    cmp rax,67
    je .fpaper
    cmp qword [rbx+DX_ENT],DXE_VERTEX
    je .vertex
    cmp qword [rbx+DX_ENT],DXE_LWPOLY
    je .lwpoly
    cmp qword [rbx+DX_ENT],DXE_POLY
    je .poly
    ; LINE/CIRCLE/ARC/POINT/TEXT/MTEXT
    cmp rax,10
    je .fx1
    cmp rax,20
    je .fy1
    cmp rax,11
    je .fx2
    cmp rax,21
    je .fy2
    cmp rax,40
    je .f40
    cmp rax,41
    je .f41
    cmp rax,50
    je .f50
    cmp rax,51
    je .f51
    cmp rax,70
    je .fflags
    cmp rax,71
    je .f71
    cmp rax,72
    je .f72
    cmp rax,73
    je .f73
    cmp rax,1
    je .ftext
    cmp rax,3
    je .ftext
    jmp .done
.flayer:
    mov rax,[rbx+DX_VPTR]
    mov [rbx+DX_ELAYPTR],rax
    mov rax,[rbx+DX_VLEN]
    mov [rbx+DX_ELAYLEN],rax
    jmp .done
.fcolor:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_ECOLOR],rax
    jmp .done
.ftrue:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_ETRUE],rax
    jmp .done
.fvis:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_EVIS],rax
    jmp .done
.fpaper:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_EPAPER],rax
    jmp .done
.fflags:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_EFLAGS],rax
    jmp .done
.fx1:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_X1],xmm0
    or qword [rbx+DX_HAS],1
    jmp .done
.fy1:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_Y1],xmm0
    or qword [rbx+DX_HAS],2
    jmp .done
.fx2:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_X2],xmm0
    or qword [rbx+DX_HAS],4
    jmp .done
.fy2:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_Y2],xmm0
    or qword [rbx+DX_HAS],8
    jmp .done
.f40:
    movsd xmm0,[rbx+DX_VDBL]
    cmp qword [rbx+DX_ENT],DXE_TEXT
    je .f40h
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    je .f40h
    movsd [rbx+DX_R],xmm0
    or qword [rbx+DX_HAS],16
    jmp .done
.f40h:
    movsd [rbx+DX_H],xmm0
    or qword [rbx+DX_HAS],16
    jmp .done
.f41:
    movsd xmm0,[rbx+DX_VDBL]
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    je .f41w
    cmp qword [rbx+DX_ENT],DXE_TEXT
    jne .done
    movsd [rbx+DX_WF],xmm0
    jmp .done
.f41w:
    movsd [rbx+DX_TWIDTH],xmm0
    jmp .done
.f50:
    movsd xmm0,[rbx+DX_VDBL]
    cmp qword [rbx+DX_ENT],DXE_ARC
    je .f50arc
    cmp qword [rbx+DX_ENT],DXE_TEXT
    je .f50rot
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    je .f50rot
    jmp .done
.f50arc:
    movsd [rbx+DX_A1],xmm0
    or qword [rbx+DX_HAS],32
    jmp .done
.f50rot:
    movsd [rbx+DX_ROT],xmm0
    mov qword [rbx+DX_ROTSET],1
    jmp .done
.f51:
    cmp qword [rbx+DX_ENT],DXE_ARC
    jne .done
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_A2],xmm0
    or qword [rbx+DX_HAS],64
    jmp .done
.f71:
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    jne .done
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_HALIGN],rax
    jmp .done
.f72:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_HALIGN],rax
    jmp .done
.f73:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_VALIGN],rax
    jmp .done
.ftext:
    cmp qword [rbx+DX_ENT],DXE_TEXT
    je .ftextadd
    cmp qword [rbx+DX_ENT],DXE_MTEXT
    jne .done
.ftextadd:
    cmp qword [rbx+DX_CHUNKS],8
    jae .done
    lea rcx,[rbx+DX_CHUNK0]
    mov rax,[rbx+DX_CHUNKS]
    shl rax,4
    add rcx,rax
    mov rax,[rbx+DX_VPTR]
    mov [rcx],rax
    mov rax,[rbx+DX_VLEN]
    mov [rcx+8],rax
    inc qword [rbx+DX_CHUNKS]
    jmp .done
.vertex:
    mov rax,[rbx+DX_CODE]
    cmp rax,10
    je .vx
    cmp rax,20
    je .vy
    cmp rax,42
    je .vbulge
    cmp rax,70
    je .vflags
    jmp .done
.vx:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_VX],xmm0
    or qword [rbx+DX_HAS],1
    jmp .done
.vy:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_VY],xmm0
    or qword [rbx+DX_HAS],2
    jmp .done
.vbulge:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_VBULGE],xmm0
    jmp .done
.vflags:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_VFLAGS],rax
    jmp .done
.lwpoly:
    mov rax,[rbx+DX_CODE]
    cmp rax,70
    je .fflags
    cmp rax,10
    je .lwx
    cmp rax,20
    je .lwy
    cmp rax,42
    je .lwbulge
    jmp .done
.lwx:
    call DxfCommitPending
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_PENDX],xmm0
    xorpd xmm0,xmm0
    movsd [rbx+DX_PENDBULGE],xmm0
    mov qword [rbx+DX_PENDVALID],1
    jmp .done
.lwy:
    cmp qword [rbx+DX_PENDVALID],0
    je .done
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_PENDY],xmm0
    mov qword [rbx+DX_PENDVALID],2
    jmp .done
.lwbulge:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_PENDBULGE],xmm0
    jmp .done
.poly:
    cmp qword [rbx+DX_CODE],70
    je .fflags
    jmp .done
.layer:
    mov rax,[rbx+DX_CODE]
    cmp rax,2
    je .layname
    cmp rax,62
    je .laycolor
    cmp rax,70
    je .layflags
    jmp .done
.layname:
    mov rax,[rbx+DX_VPTR]
    mov [rbx+DX_LAYNAMEPTR],rax
    mov rax,[rbx+DX_VLEN]
    mov [rbx+DX_LAYNAMELEN],rax
    jmp .done
.laycolor:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_LAYCOLOR],rax
    jmp .done
.layflags:
    mov rax,[rbx+DX_VINT]
    mov [rbx+DX_LAYFLAGS],rax
    jmp .done
.secname:
    cmp qword [rbx+DX_CODE],2
    jne .done
    lea rsi,[rel DxfStrHeader]
    call DxfStrEq
    test eax,eax
    jnz .secheader
    lea rsi,[rel DxfStrTables]
    call DxfStrEq
    test eax,eax
    jnz .sectables
    lea rsi,[rel DxfStrBlocks]
    call DxfStrEq
    test eax,eax
    jnz .secblocks
    lea rsi,[rel DxfStrEntities]
    call DxfStrEq
    test eax,eax
    jnz .secentities
    mov qword [rbx+DX_SEC],DXS_OTHER
    jmp .done
.secheader:
    mov qword [rbx+DX_SEC],DXS_HEADER
    jmp .done
.sectables:
    mov qword [rbx+DX_SEC],DXS_TABLES
    jmp .done
.secblocks:
    mov qword [rbx+DX_SEC],DXS_BLOCKS
    jmp .done
.secentities:
    mov qword [rbx+DX_SEC],DXS_ENTITIES
    jmp .done
.header:
    cmp qword [rbx+DX_CODE],9
    je .hdrvar
    cmp qword [rbx+DX_HDRVAR],1
    je .hdrextmin
    cmp qword [rbx+DX_HDRVAR],2
    je .hdrextmax
    jmp .done
.hdrvar:
    lea rsi,[rel DxfStrExtmin]
    call DxfStrEq
    test eax,eax
    jnz .hvmin
    lea rsi,[rel DxfStrExtmax]
    call DxfStrEq
    test eax,eax
    jnz .hvmax
    mov qword [rbx+DX_HDRVAR],0
    jmp .done
.hvmin:
    mov qword [rbx+DX_HDRVAR],1
    jmp .done
.hvmax:
    mov qword [rbx+DX_HDRVAR],2
    jmp .done
.hdrextmin:
    cmp qword [rbx+DX_CODE],10
    je .extminx
    cmp qword [rbx+DX_CODE],20
    je .extminy
    jmp .done
.extminx:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_EXTMINX],xmm0
    or qword [rbx+DX_HASEXT],1
    jmp .done
.extminy:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_EXTMINY],xmm0
    or qword [rbx+DX_HASEXT],2
    jmp .done
.hdrextmax:
    cmp qword [rbx+DX_CODE],10
    je .extmaxx
    cmp qword [rbx+DX_CODE],20
    je .extmaxy
    jmp .done
.extmaxx:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_EXTMAXX],xmm0
    or qword [rbx+DX_HASEXT],4
    jmp .done
.extmaxy:
    movsd xmm0,[rbx+DX_VDBL]
    movsd [rbx+DX_EXTMAXY],xmm0
    or qword [rbx+DX_HASEXT],8
.done:
    leave
    ret

; DxfParsePass -> eax 1 termine (DX_SAWSEC=0 si pas un DXF), 0 budget
DxfParsePass:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov qword [rbx+DX_SEC],DXS_NONE
    mov qword [rbx+DX_ENT],DXE_NONE
    mov qword [rbx+DX_POLYACT],0
    mov qword [rbx+DX_HDRVAR],0
    mov qword [rbx+DX_SAWSEC],0
    mov qword [rbx+DX_PARSEERR],0
    call DxfResetPoints
.loop:
    call DxfNextPair
    cmp eax,-1
    je .budget
    test eax,eax
    jz .eof
    cmp qword [rbx+DX_CODE],999
    je .loop
    cmp qword [rbx+DX_SAWSEC],0
    jne .seen
    ; premiere paire utile : 0 SECTION obligatoire
    cmp qword [rbx+DX_CODE],0
    jne .notdxf
    lea rsi,[rel DxfStrSection]
    call DxfStrEq
    test eax,eax
    jz .notdxf
    mov qword [rbx+DX_SAWSEC],1
    mov qword [rbx+DX_SEC],DXS_EXPECT
    jmp .loop
.notdxf:
    mov qword [rbx+DX_PARSEERR],1
    mov eax,1
    leave
    ret
.seen:
    cmp qword [rbx+DX_CODE],0
    jne .field
    call DxfFlushEntity
    cmp qword [rbx+DX_BUDGETERR],0
    jne .budget
    lea rsi,[rel DxfStrSection]
    call DxfStrEq
    test eax,eax
    jnz .section
    lea rsi,[rel DxfStrEndsec]
    call DxfStrEq
    test eax,eax
    jnz .endsec
    lea rsi,[rel DxfStrEof]
    call DxfStrEq
    test eax,eax
    jnz .eofpair
    call DxfStartEntity
    jmp .loop
.section:
    cmp qword [rbx+DX_POLYACT],0
    je .section2
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
.section2:
    mov qword [rbx+DX_SEC],DXS_EXPECT
    mov qword [rbx+DX_ENT],DXE_NONE
    jmp .loop
.endsec:
    cmp qword [rbx+DX_POLYACT],0
    je .endsec2
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
.endsec2:
    mov qword [rbx+DX_SEC],DXS_NONE
    mov qword [rbx+DX_ENT],DXE_NONE
    jmp .loop
.eofpair:
    cmp qword [rbx+DX_POLYACT],0
    je .eofdone
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
.eofdone:
    mov eax,1
    leave
    ret
.field:
    call DxfField
    cmp qword [rbx+DX_BUDGETERR],0
    jne .budget
    jmp .loop
.eof:
    cmp qword [rbx+DX_SAWSEC],0
    je .eofret
    call DxfFlushEntity
    cmp qword [rbx+DX_POLYACT],0
    je .eofret
    mov edi,1
    call DxfFlushPolyline
    mov qword [rbx+DX_POLYACT],0
.eofret:
    cmp qword [rbx+DX_BUDGETERR],0
    jne .budget
    mov eax,1
    leave
    ret
.budget:
    xor eax,eax
    leave
    ret

; DecodeDxfNative(rcx=buf, rdx=len, r8d=thumbSize, r9=info) -> eax 1/0/2/3
DecodeDxfNative:
    push rbp
    mov rbp,rsp
    push rbx
    push r12
    push r13
    push r14
    push r15
    push rdi
    sub rsp,DX_CTXSIZE
    lea rbx,[rsp]                 ; ctx (rsp%16==0 avant les call)
    test r9,r9
    jz .ret0bare
    mov r14,rcx                   ; buf (rep stosb ecrase rcx/rdi/rax)
    mov rdi,rbx
    xor eax,eax
    mov ecx,DX_CTXSIZE
    rep stosb
    mov [rbx+DX_BUF],r14
    mov [rbx+DX_LEN],rdx
    mov r8d,r8d
    mov [rbx+DX_THUMB],r8
    mov [rbx+DX_INFO],r9
    mov rcx,r9
    call BudgetInit
    mov rax,[rbx+DX_INFO]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'X'
    mov qword [rax+INF_WORKNEED],DXF_WORKNEED
    mov qword [rax+INF_DIAG0],0
    mov qword [rax+INF_DIAG1],0
    mov dword [rax+INF_DETAIL],40+(1<<12)
    cmp qword [rbx+DX_BUF],0
    je .failparse
    cmp qword [rbx+DX_LEN],4
    jb .failparse
    ; binaire ?
    cmp qword [rbx+DX_LEN],22
    jb .ascii
    mov rcx,[rbx+DX_BUF]
    lea rsi,[rel DxfBinarySig]
    xor edx,edx
.sigloop:
    cmp edx,22
    jae .binary
    movzx eax,byte [rcx+rdx]
    cmp al,[rsi+rdx]
    jne .ascii
    inc edx
    jmp .sigloop
.binary:
    mov qword [rbx+DX_BINARY],1
    mov r12,22                    ; position de depart
    mov rax,[rbx+DX_INFO]
    mov dword [rax+INF_DETAIL],40+(2<<12)
    jmp .workcheck
.ascii:
    xor r12d,r12d
    cmp qword [rbx+DX_LEN],3
    jb .workcheck
    mov rcx,[rbx+DX_BUF]
    cmp byte [rcx],0xEF
    jne .workcheck
    cmp byte [rcx+1],0xBB
    jne .workcheck
    cmp byte [rcx+2],0xBF
    jne .workcheck
    mov r12,3
.workcheck:
    mov rax,[rbx+DX_INFO]
    cmp qword [rax+INF_WORKPTR],0
    je .budget0
    cmp qword [rax+INF_WORKSIZE],DXF_WORKNEED
    jb .budget0
    mov qword [rbx+DX_HASWORK],1
.budget0:
    mov rcx,[rbx+DX_INFO]
    mov rdx,[rbx+DX_LEN]
    shr rdx,3
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz .failbudget
    ; ---- passe 0 : bbox + calques
    mov qword [rbx+DX_PASS],0
    mov [rbx+DX_POS],r12
    mov qword [rbx+DX_PAIRS],0
    call DxfParsePass
    test eax,eax
    jz .failbudget
    cmp qword [rbx+DX_SAWSEC],0
    je .failparse
    cmp qword [rbx+DX_DRAWN],0
    je .failnoent
    cmp qword [rbx+DX_HASBB],0
    je .failnoent
    ; ---- cadrage : marge 2,5 % du grand cote
    movsd xmm0,[rbx+DX_BBMAXX]
    subsd xmm0,[rbx+DX_BBMINX]
    movsd [rbx+DX_TMP4],xmm0      ; bw
    movsd xmm1,[rbx+DX_BBMAXY]
    subsd xmm1,[rbx+DX_BBMINY]
    movsd [rbx+DX_TMP5],xmm1      ; bh
    comisd xmm0,xmm0
    jp .failbbox
    comisd xmm1,xmm1
    jp .failbbox
    xorpd xmm2,xmm2
    comisd xmm0,xmm2
    jb .failbbox
    comisd xmm1,xmm2
    jb .failbbox
    movsd xmm2,xmm0
    comisd xmm2,xmm1
    jae .span
    movsd xmm2,xmm1
.span:
    comisd xmm2,[rel DxfD0]
    ja .margin
    movsd xmm2,[rel DxfD1]        ; point unique : etendue 1
    movsd xmm0,[rbx+DX_BBMINX]
    subsd xmm0,[rel DxfD05]
    movsd [rbx+DX_BBMINX],xmm0
    movsd xmm0,[rbx+DX_BBMAXX]
    addsd xmm0,[rel DxfD05]
    movsd [rbx+DX_BBMAXX],xmm0
    movsd xmm0,[rbx+DX_BBMINY]
    subsd xmm0,[rel DxfD05]
    movsd [rbx+DX_BBMINY],xmm0
    movsd xmm0,[rbx+DX_BBMAXY]
    addsd xmm0,[rel DxfD05]
    movsd [rbx+DX_BBMAXY],xmm0
    movsd xmm0,[rel DxfD1]
    movsd [rbx+DX_TMP4],xmm0
    movsd [rbx+DX_TMP5],xmm0
.margin:
    mulsd xmm2,[rel DxfMargin]
    movsd [rbx+DX_TMP6],xmm2      ; marge
    movsd xmm0,[rbx+DX_BBMINX]
    subsd xmm0,xmm2
    movsd [rbx+DX_BBMINX],xmm0
    movsd xmm0,[rbx+DX_BBMAXX]
    addsd xmm0,xmm2
    movsd [rbx+DX_BBMAXX],xmm0
    movsd xmm0,[rbx+DX_BBMINY]
    subsd xmm0,xmm2
    movsd [rbx+DX_BBMINY],xmm0
    movsd xmm0,[rbx+DX_BBMAXY]
    addsd xmm0,xmm2
    movsd [rbx+DX_BBMAXY],xmm0
    movsd xmm0,[rbx+DX_TMP4]
    movsd xmm1,[rbx+DX_TMP6]
    addsd xmm1,xmm1
    addsd xmm0,xmm1
    movsd [rbx+DX_TMP4],xmm0      ; bw avec marge
    movsd xmm0,[rbx+DX_TMP5]
    addsd xmm0,xmm1
    movsd [rbx+DX_TMP5],xmm0      ; bh avec marge
    ; ---- dimensions de sortie dans la boite
    mov rax,[rbx+DX_THUMB]
    test rax,rax
    jg .thumb1
    mov rax,256
.thumb1:
    cmp rax,1024
    jbe .thumb2
    mov rax,1024
.thumb2:
    cmp rax,8
    jae .thumb3
    mov rax,8
.thumb3:
    mov [rbx+DX_THUMB],rax
    movsd xmm0,[rbx+DX_TMP4]
    comisd xmm0,[rbx+DX_TMP5]
    jb .tall
    mov [rbx+DX_OUTW],rax
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbx+DX_TMP5]
    divsd xmm0,[rbx+DX_TMP4]
    roundsd xmm0,xmm0,0
    cvttsd2si rax,xmm0
    jmp .clampout
.tall:
    mov [rbx+DX_OUTH],rax
    cvtsi2sd xmm0,rax
    mulsd xmm0,[rbx+DX_TMP4]
    divsd xmm0,[rbx+DX_TMP5]
    roundsd xmm0,xmm0,0
    cvttsd2si rax,xmm0
    mov [rbx+DX_OUTW],rax
    mov rax,[rbx+DX_OUTH]
    jmp .dimsdone
.clampout:
    cmp rax,1
    jge .co1
    mov rax,1
.co1:
    cmp rax,[rbx+DX_THUMB]
    jbe .co2
    mov rax,[rbx+DX_THUMB]
.co2:
    mov [rbx+DX_OUTH],rax
.dimsdone:
    ; borner aussi OUTW dans le cas tall
    mov rax,[rbx+DX_OUTW]
    cmp rax,1
    jge .dw1
    mov rax,1
    mov [rbx+DX_OUTW],rax
.dw1:
    cmp rax,[rbx+DX_THUMB]
    jbe .dw2
    mov rax,[rbx+DX_THUMB]
    mov [rbx+DX_OUTW],rax
.dw2:
    mov rax,[rbx+DX_INFO]
    mov edx,[rbx+DX_OUTW]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbx+DX_OUTH]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    ; echelle uniforme + centrage (centres de pixels entiers)
    mov rax,[rbx+DX_OUTW]
    dec rax
    cvtsi2sd xmm0,rax
    divsd xmm0,[rbx+DX_TMP4]      ; sx
    mov rax,[rbx+DX_OUTH]
    dec rax
    cvtsi2sd xmm1,rax
    divsd xmm1,[rbx+DX_TMP5]      ; sy
    comisd xmm0,xmm1
    jbe .scale
    movsd xmm0,xmm1
.scale:
    movsd [rbx+DX_SCALE],xmm0
    mov rax,[rbx+DX_OUTW]
    dec rax
    cvtsi2sd xmm0,rax
    movsd xmm1,[rbx+DX_TMP4]
    mulsd xmm1,[rbx+DX_SCALE]
    subsd xmm0,xmm1
    divsd xmm0,[rel DxfD2]
    movsd [rbx+DX_MAPOX],xmm0
    mov rax,[rbx+DX_OUTH]
    dec rax
    cvtsi2sd xmm0,rax
    movsd xmm1,[rbx+DX_TMP5]
    mulsd xmm1,[rbx+DX_SCALE]
    subsd xmm0,xmm1
    divsd xmm0,[rel DxfD2]
    movsd [rbx+DX_MAPOY],xmm0
    ; ---- capacites
    mov rax,[rbx+DX_OUTW]
    imul rax,[rbx+DX_OUTH]
    mov [rbx+DX_TMP7],rax         ; pixels
    shl rax,2
    mov rcx,[rbx+DX_INFO]
    cmp qword [rcx+INF_OUTPTR],0
    je .outsmall
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    cmp qword [rbx+DX_HASWORK],0
    je .worksmall
    mov rcx,[rbx+DX_INFO]
    mov rdx,[rbx+DX_TMP7]
    shr rdx,2
    add rdx,1024
    call BudgetCharge
    test eax,eax
    jz .failbudget
    ; fond blanc opaque
    mov rax,[rbx+DX_INFO]
    mov rdi,[rax+INF_OUTPTR]
    mov rcx,[rbx+DX_TMP7]
    mov eax,0xFFFFFFFF
    rep stosd
    ; ---- passe 1 : dessin
    mov qword [rbx+DX_PASS],1
    mov [rbx+DX_POS],r12
    mov qword [rbx+DX_PAIRS],0
    mov qword [rbx+DX_DRAWN],0
    mov qword [rbx+DX_IGNORED],0
    mov qword [rbx+DX_BUDGETERR],0
    call DxfParsePass
    test eax,eax
    jz .failbudget
    mov rax,[rbx+DX_INFO]
    mov rcx,[rbx+DX_DRAWN]
    mov [rax+INF_DIAG0],rcx
    mov rcx,[rbx+DX_IGNORED]
    mov [rax+INF_DIAG1],rcx
    mov eax,1
    jmp .epilogue
.outsmall:
    mov rax,[rbx+DX_INFO]
    mov byte [rax+INF_DETAIL],16
    call .diag
    mov eax,2
    jmp .epilogue
.worksmall:
    mov rax,[rbx+DX_INFO]
    mov byte [rax+INF_DETAIL],17
    call .diag
    mov eax,3
    jmp .epilogue
.failparse:
    mov edx,1
    jmp .failreason
.failnoent:
    mov edx,2
    jmp .failreason
.failbbox:
    mov edx,3
.failreason:
    mov rax,[rbx+DX_BINARY]
    test rax,rax
    jz .frascii
    mov eax,2
    jmp .frfmt
.frascii:
    mov eax,1
.frfmt:
    shl eax,4
    or eax,edx
    shl eax,8
    or eax,40
    mov rcx,[rbx+DX_INFO]
    mov [rcx+INF_DETAIL],eax
    call .diag
    xor eax,eax
    jmp .epilogue
.failbudget:
    call .diag
    xor eax,eax
    jmp .epilogue
.diag:
    mov rax,[rbx+DX_INFO]
    mov rcx,[rbx+DX_DRAWN]
    mov [rax+INF_DIAG0],rcx
    mov rcx,[rbx+DX_IGNORED]
    mov [rax+INF_DIAG1],rcx
    ret
.ret0bare:
    xor eax,eax
    add rsp,DX_CTXSIZE
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
.epilogue:
    add rsp,DX_CTXSIZE
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    pop rbp
    ret
%endif
