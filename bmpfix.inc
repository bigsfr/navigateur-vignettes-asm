; ============================================================================
; bmpfix.inc - decodeur BMP complet 100% assembleur maison, Haswell x86-64
; Aucun appel Windows, aucune librairie : fonction pure memoire -> BGRA.
; A inclure APRES decoders.inc (BudgetInit/BudgetCharge/INF_*).
;
; DecodeBmpRleNative(rcx=buf, rdx=len, r8d=thumbSize, r9=info)
;   Meme ABI que decoders.inc : sortie pleine resolution BGRA
;   (outW=srcW, outH=srcH, redimensionnement par MakeThumb cote main),
;   retour eax : 1 ok, 0 echec, 2 outCap insuffisant (srcW/H/outW/H
;   poses), 3 workSize insuffisant (workNeeded pose).
;   work : 1024 octets (palette BGRA 256 entrees) si bpp<=8, sinon 0.
;   detail (info+64) : 39 (libre, bilan detail 32-39 de main.asm deja
;   imprime ; libelle a ajouter cote main) | bpp<<8 | compression<<16 ;
;   octet bas ecrase par 16/17 (capacites) ou 33 (budget) comme les
;   autres decodeurs, contexte conserve.
;   Registres preserves : rbx, rbp, rdi, rsi, r12-r15 (Win64).
;
; Couverture (superset strict du .bmp inline de main.asm v40, qui ne
; connaissait que 8/24/32bpp sans lire le champ compression : NEW-10
; RLE8 refuse par le controle de taille brute, NEW-11 RLE8 "decode"
; comme du brut = 98% de pixels faux, 1bpp et 4bpp refuses) :
;   - en-tete fichier "BM" + DIB 12 (BITMAPCOREHEADER, palette RGB
;     3 octets) ou DIB >=40 (40/52/56/108/124 et ulterieurs) ;
;   - bpp 1/4/8 palette (clrUsed respecte, 0 = 2^bpp, borne a 2^bpp),
;     16 (555 par defaut), 24, 32 ; lignes bottom-up et top-down
;     (hauteur negative, y compris RLE hors spec mais lu par Pillow) ;
;   - compression 0 (brut), 1 = BI_RLE8 (8bpp), 2 = BI_RLE4 (4bpp),
;     3 = BI_BITFIELDS (16/32bpp, masques apres en-tete si DIB=40,
;     dans l'en-tete si DIB>=52, alpha si DIB>=56 et masque non nul) ;
;   - RLE : runs encodes, absolus (padding mot), EOL 00 00, EOF 00 01,
;     delta 00 02 ; curseur clippe aux bornes (un run qui depasse la
;     ligne est tronque, jamais d'ecriture hors sortie) ; pixels non
;     ecrits = palette[0] (flux sparse/delta legitime, Pillow le
;     refuse : divergence assumee, vignette plutot que placeholder) ;
;     fin de flux sans EOF acceptee si couverture complete ou EOL
;     au-dela de la derniere ligne (Wallp0.iaf : 768 EOL, pas d'EOF) ;
;     flux tronque avant couverture complete = echec.
;   - alpha : palette et 32bpp compression 0 = opaque (Pillow lit
;     32bpp BI_RGB en RGB, l'octet reserve n'est pas un alpha ; le
;     .bmp inline v40 le gardait, d'ou vignettes transparentes) ;
;     alpha reel seulement via masque bitfields DIB>=56.
;   - echelle bitfields/16bpp : (v*255)/max plancher, comme Pillow
;     (555 : 16 -> 131, 565 vert 32 -> 129).
;   - bornes : w/h <= 16384, <= 64 Mpx (comme GIF/AllocPixels),
;     palette entiere avant les donnees et dans le fichier, donnees
;     brutes entieres dans le fichier, budget charge d'avance
;     (pixels/4 + len/4 + 4096 unites, detail 33 si depasse).
; Refuse (detail 39) : DIB 13..39, planes != 1, bpp hors liste,
; compression 4/5 (JPEG/PNG embarques), 11/12/13 (CMYK), RLE sur
; mauvais bpp, dimensions nulles/negatives (largeur <=0, h=INT_MIN).
; ============================================================================

; BmpChan(eax=pixel, edx=masque) -> eax canal 0..255 ; clobbers rcx,rdx
BmpChan:
    test edx,edx
    jz .zero
    and eax,edx
    tzcnt ecx,edx
    shr eax,cl
    shr edx,cl                    ; max du canal
    mov ecx,edx
    imul eax,eax,255
    xor edx,edx
    div ecx
    ret
.zero:
    xor eax,eax
    ret

; BmpRlePut(eax=index palette) : cadre DecodeBmpRleNative partage (rbp).
; Ecrit au curseur [rbp-184]=x [rbp-192]=y si dans les bornes, compte
; [rbp-208]=ecrits. N'avance pas x (appelant). Clobbers rax,rcx,rdx.
BmpRlePut:
    mov ecx,eax                   ; index
    cmp qword [rbp-192],0
    jl .ret
    mov rax,[rbp-56]              ; h
    cmp [rbp-192],rax
    jae .ret
    cmp qword [rbp-184],0
    jl .ret
    mov rax,[rbp-48]              ; w
    cmp [rbp-184],rax
    jae .ret
    mov rax,[rbp-192]
    cmp qword [rbp-64],0          ; topdown
    jne .row                      ; top-down : ligne = y
    mov rax,[rbp-56]
    dec rax
    sub rax,[rbp-192]             ; bottom-up : ligne = h-1-y
.row:
    imul rax,[rbp-48]
    add rax,[rbp-184]
    mov rdx,[rbp-128]             ; outPtr
    lea rdx,[rdx+rax*4]
    mov rax,[rbp-136]             ; workPtr (palette BGRA)
    mov eax,[rax+rcx*4]
    mov [rdx],eax
    inc qword [rbp-208]
.ret:
    ret

DecodeBmpRleNative:
    push rbp
    mov rbp,rsp
    push rdi
    sub rsp,280                   ; locaux [rbp-16..rbp-240] + shadow Win64
    ; decalage : rdi sauvegarde occupe [rbp-8], locaux a partir de -16
    mov [rbp-16],rcx              ; buf
    mov [rbp-24],rdx              ; len
    mov [rbp-32],r9               ; info
    mov [rbp-40],r8               ; thumb (ignore, pleine resolution)
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],39
    cmp qword [rbp-24],18
    jb .fail
    mov rax,[rbp-16]
    cmp word [rax],0x4D42         ; "BM"
    jne .fail
    mov eax,[rax+10]
    mov [rbp-88],rax              ; dataOff
    mov rax,[rbp-16]
    mov eax,[rax+14]
    mov [rbp-96],rax              ; dibSize
    cmp eax,12
    je .core
    cmp eax,40
    jb .fail                      ; DIB 13..39 refuse
    cmp qword [rbp-24],54
    jb .fail
    mov rax,[rbp-16]
    movsxd rax,dword [rax+18]
    mov [rbp-48],rax              ; w (signe)
    mov rax,[rbp-16]
    movsxd rax,dword [rax+22]
    mov [rbp-56],rax              ; h signe temporaire
    mov rax,[rbp-16]
    cmp word [rax+26],1           ; planes
    jne .fail
    movzx eax,word [rax+28]
    mov [rbp-72],rax              ; bpp
    mov rax,[rbp-16]
    mov eax,[rax+30]
    mov [rbp-80],rax              ; compression
    mov rax,[rbp-16]
    mov eax,[rax+46]
    mov [rbp-104],rax             ; clrUsed
    mov qword [rbp-120],4         ; taille entree palette
    mov rax,[rbp-96]
    add rax,14
    mov [rbp-112],rax             ; palStart (ajuste si bitfields DIB40)
    ; masques par defaut
    mov qword [rbp-152],0x7C00    ; R (16bpp 555)
    mov qword [rbp-160],0x03E0    ; G
    mov qword [rbp-168],0x001F    ; B
    mov qword [rbp-176],0         ; A
    cmp qword [rbp-80],3
    jne .dims
    cmp qword [rbp-96],52
    jae .maskhdr
    ; DIB=40 + bitfields : masques a 54, palette apres
    cmp qword [rbp-24],66
    jb .fail
    mov rax,[rbp-16]
    mov eax,[rax+54]
    mov [rbp-152],rax
    mov rax,[rbp-16]
    mov eax,[rax+58]
    mov [rbp-160],rax
    mov rax,[rbp-16]
    mov eax,[rax+62]
    mov [rbp-168],rax
    mov qword [rbp-112],66
    jmp .dims
.maskhdr:
    mov rax,[rbp-16]
    mov eax,[rax+54]
    mov [rbp-152],rax
    mov rax,[rbp-16]
    mov eax,[rax+58]
    mov [rbp-160],rax
    mov rax,[rbp-16]
    mov eax,[rax+62]
    mov [rbp-168],rax
    cmp qword [rbp-96],56
    jb .dims
    mov rax,[rbp-16]
    mov eax,[rax+66]
    mov [rbp-176],rax             ; masque alpha (V3+)
    jmp .dims
.core:
    cmp qword [rbp-24],26
    jb .fail
    mov rax,[rbp-16]
    movzx eax,word [rax+18]
    mov [rbp-48],rax              ; w
    mov rax,[rbp-16]
    movzx eax,word [rax+20]
    mov [rbp-56],rax              ; h (toujours bottom-up)
    mov rax,[rbp-16]
    cmp word [rax+22],1
    jne .fail
    movzx eax,word [rax+24]
    mov [rbp-72],rax              ; bpp
    mov qword [rbp-80],0          ; compression
    mov qword [rbp-104],0         ; clrUsed
    mov qword [rbp-120],3         ; palette RGB 3 octets
    mov qword [rbp-112],26        ; palStart
    mov qword [rbp-152],0x7C00
    mov qword [rbp-160],0x03E0
    mov qword [rbp-168],0x001F
    mov qword [rbp-176],0
.dims:
    ; detail contexte : 39 | bpp<<8 | comp<<16
    mov rax,[rbp-72]
    shl rax,8
    mov rcx,[rbp-80]
    shl rcx,16
    or rax,rcx
    or rax,39
    mov rcx,[rbp-32]
    mov [rcx+INF_DETAIL],eax
    cmp qword [rbp-48],0
    jle .fail                     ; largeur <= 0
    cmp qword [rbp-48],16384
    ja .fail
    mov qword [rbp-64],0          ; topdown
    cmp qword [rbp-56],0
    je .fail
    jg .hpos
    cmp qword [rbp-56],-2147483648
    je .fail
    neg qword [rbp-56]
    mov qword [rbp-64],1
.hpos:
    cmp qword [rbp-56],16384
    ja .fail
    mov rax,[rbp-48]
    imul rax,[rbp-56]
    cmp rax,67108864
    ja .fail
    mov [rbp-184],rax             ; total pixels (temporaire, RLE x ensuite)
    ; bpp / compression compatibles
    mov rax,[rbp-72]
    cmp eax,1
    je .bppok
    cmp eax,4
    je .bppok
    cmp eax,8
    je .bppok
    cmp eax,16
    je .bppok
    cmp eax,24
    je .bppok
    cmp eax,32
    je .bppok
    jmp .fail
.bppok:
    cmp qword [rbp-80],0
    je .compok
    cmp qword [rbp-80],1
    je .comp1
    cmp qword [rbp-80],2
    je .comp2
    cmp qword [rbp-80],3
    je .comp3
    jmp .fail
.comp1:
    cmp qword [rbp-72],8
    jne .fail
    jmp .compok
.comp2:
    cmp qword [rbp-72],4
    jne .fail
    jmp .compok
.comp3:
    cmp qword [rbp-72],16
    je .compok
    cmp qword [rbp-72],32
    jne .fail
    ; 32bpp bitfields sans masques poses (DIB>=52 deja lus, DIB40 lus) :
    ; si les trois masques RGB sont nuls, defaut BGRA
    mov rax,[rbp-152]
    or rax,[rbp-160]
    or rax,[rbp-168]
    jnz .compok
    mov qword [rbp-152],0x00FF0000
    mov qword [rbp-160],0x0000FF00
    mov qword [rbp-168],0x000000FF
.compok:
    cmp qword [rbp-72],16
    jne .info
    cmp qword [rbp-80],3
    je .info
    ; 16bpp brut : masques 555 deja poses
.info:
    mov rax,[rbp-32]
    mov edx,[rbp-48]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-56]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'B'
    mov rcx,[rax+INF_OUTPTR]
    mov [rbp-128],rcx             ; outPtr (reutilise : voir note bas)
    mov rcx,[rax+INF_WORKPTR]
    mov [rbp-136],rcx             ; workPtr
    ; capacite sortie
    mov rax,[rbp-184]
    shl rax,2
    mov rcx,[rbp-32]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    cmp qword [rbp-72],8
    ja .nowork
    cmp qword [rcx+INF_WORKSIZE],1024
    jb .worksmall
.nowork:
    ; budget d'avance : pixels/4 + len/4 + 4096
    mov rdx,[rbp-184]
    shr rdx,2
    mov rax,[rbp-24]
    shr rax,2
    add rdx,rax
    add rdx,4096
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .fail                      ; detail 33 pose par BudgetCharge
    ; palette -> work BGRA[256]
    cmp qword [rbp-72],8
    ja .data
    mov rcx,[rbp-72]
    mov eax,1
    shl rax,cl                    ; 2^bpp
    mov rcx,rax
    mov [rbp-144],rcx             ; palMax
    mov rax,[rbp-104]
    test rax,rax
    jnz .clrhave
    mov rax,rcx
.clrhave:
    cmp rax,rcx
    jbe .clrok
    mov rax,rcx                   ; clrUsed borne (Pillow refuse >2^bpp)
.clrok:
    mov [rbp-104],rax             ; palCount effectif
    imul rax,[rbp-120]
    add rax,[rbp-112]
    cmp rax,[rbp-24]
    ja .fail                      ; palette hors fichier
    cmp rax,[rbp-88]
    ja .fail                      ; palette recouvre les donnees
    xor r10d,r10d
.palloop:
    cmp r10,256
    jae .data
    cmp r10,[rbp-104]
    jae .palblack
    mov rax,r10
    imul rax,[rbp-120]
    add rax,[rbp-112]
    add rax,[rbp-16]
    movzx edx,byte [rax]          ; B
    movzx ecx,byte [rax+1]        ; G
    shl ecx,8
    or edx,ecx
    movzx ecx,byte [rax+2]        ; R
    shl ecx,16
    or edx,ecx
    or edx,0xFF000000
    jmp .palstore
.palblack:
    mov edx,0xFF000000
.palstore:
    mov rax,[rbp-136]
    mov [rax+r10*4],edx
    inc r10
    jmp .palloop
.data:
    mov rax,[rbp-88]
    cmp rax,[rbp-24]
    ja .fail                      ; dataOff hors fichier
    cmp qword [rbp-80],1
    je .rle
    cmp qword [rbp-80],2
    je .rle
    ; ---- brut : stride aligne 4, donnees entieres requises
    mov rax,[rbp-48]
    imul rax,[rbp-72]
    add rax,31
    shr rax,5
    shl rax,2
    mov [rbp-144],rax             ; stride
    imul rax,[rbp-56]
    add rax,[rbp-88]
    cmp rax,[rbp-24]
    ja .fail
    mov qword [rbp-192],0         ; y dest (haut -> bas)
.rawy:
    mov rax,[rbp-192]
    cmp rax,[rbp-56]
    jae .ok
    cmp qword [rbp-64],0
    jne .rawsrc
    mov rax,[rbp-56]
    dec rax
    sub rax,[rbp-192]
.rawsrc:
    imul rax,[rbp-144]
    add rax,[rbp-88]
    add rax,[rbp-16]
    mov [rbp-200],rax             ; srcRow
    mov rax,[rbp-192]
    imul rax,[rbp-48]
    shl rax,2
    add rax,[rbp-128]
    mov [rbp-208],rax             ; dstRow
    mov qword [rbp-216],0         ; x
.rawx:
    mov rax,[rbp-216]
    cmp rax,[rbp-48]
    jae .rawxdone
    mov rdx,[rbp-208]
    lea rdx,[rdx+rax*4]           ; dest pixel
    mov rax,[rbp-72]
    cmp eax,8
    je .raw8
    cmp eax,4
    je .raw4
    cmp eax,1
    je .raw1
    cmp eax,24
    je .raw24
    cmp eax,32
    je .raw32
    ; 16bpp
    mov rax,[rbp-216]
    shl rax,1
    add rax,[rbp-200]
    movzx r11d,word [rax]
    jmp .chan
.raw8:
    mov rax,[rbp-200]
    add rax,[rbp-216]
    movzx eax,byte [rax]
    jmp .palpx
.raw4:
    mov rax,[rbp-216]
    shr rax,1
    add rax,[rbp-200]
    movzx eax,byte [rax]
    test qword [rbp-216],1
    jnz .raw4lo
    shr eax,4
    jmp .palpx
.raw4lo:
    and eax,15
    jmp .palpx
.raw1:
    mov rax,[rbp-216]
    shr rax,3
    add rax,[rbp-200]
    movzx eax,byte [rax]
    mov rcx,[rbp-216]
    and ecx,7
    mov r11d,7
    sub r11d,ecx
    mov ecx,r11d
    shr eax,cl
    and eax,1
.palpx:
    mov rcx,[rbp-136]
    mov eax,[rcx+rax*4]
    mov [rdx],eax
    jmp .rawnext
.raw24:
    mov rax,[rbp-216]
    lea rax,[rax+rax*2]
    add rax,[rbp-200]
    movzx ecx,byte [rax]
    movzx r11d,byte [rax+1]
    shl r11d,8
    or ecx,r11d
    movzx r11d,byte [rax+2]
    shl r11d,16
    or ecx,r11d
    or ecx,0xFF000000
    mov [rdx],ecx
    jmp .rawnext
.raw32:
    cmp qword [rbp-80],3
    je .raw32bf
    mov rax,[rbp-216]
    shl rax,2
    add rax,[rbp-200]
    mov ecx,[rax]
    or ecx,0xFF000000             ; alpha reserve ignore (Pillow RGB)
    mov [rdx],ecx
    jmp .rawnext
.raw32bf:
    mov rax,[rbp-216]
    shl rax,2
    add rax,[rbp-200]
    mov r11d,[rax]
.chan:
    ; r11d = pixel brut, rdx = dest ; canaux via masques
    mov [rbp-224],rdx
    mov eax,r11d
    mov edx,[rbp-168]
    call BmpChan
    mov [rbp-232],rax             ; B
    mov eax,r11d
    mov edx,[rbp-160]
    call BmpChan
    shl rax,8
    or [rbp-232],rax              ; G
    mov eax,r11d
    mov edx,[rbp-152]
    call BmpChan
    shl rax,16
    or [rbp-232],rax              ; R
    cmp qword [rbp-176],0
    je .opaque
    mov eax,r11d
    mov edx,[rbp-176]
    call BmpChan
    shl rax,24
    or [rbp-232],rax              ; A
    jmp .chanstore
.opaque:
    or dword [rbp-232],0xFF000000
.chanstore:
    mov rax,[rbp-232]
    mov rdx,[rbp-224]
    mov [rdx],eax
.rawnext:
    inc qword [rbp-216]
    jmp .rawx
.rawxdone:
    inc qword [rbp-192]
    jmp .rawy
    ; ---- RLE8 / RLE4
.rle:
    cmp qword [rbp-88],0
    je .fail
    mov rax,[rbp-88]
    cmp rax,[rbp-24]
    jae .fail                     ; aucun octet de flux
    ; pre-remplissage palette[0] (sparse/delta)
    mov rax,[rbp-136]
    mov eax,[rax]
    mov rdi,[rbp-128]
    mov rcx,[rbp-184]
    rep stosd
    mov qword [rbp-184],0         ; x curseur
    mov qword [rbp-192],0         ; y curseur (0 = 1re ligne du flux)
    mov rax,[rbp-88]
    mov [rbp-200],rax             ; pos flux
    mov qword [rbp-208],0         ; pixels ecrits dans les bornes
    mov rax,[rbp-48]
    imul rax,[rbp-56]
    mov [rbp-216],rax             ; total
.rleloop:
    mov rax,[rbp-200]
    add rax,2
    cmp rax,[rbp-24]
    ja .rleend                    ; flux epuise
    mov rcx,[rbp-16]
    add rcx,[rbp-200]
    movzx eax,byte [rcx]          ; a
    movzx edx,byte [rcx+1]        ; b
    add qword [rbp-200],2
    test eax,eax
    jnz .rlerun
    cmp edx,0
    je .rleeol
    cmp edx,1
    je .ok                        ; EOF explicite : sparse accepte
    cmp edx,2
    je .rledelta
    ; absolu : edx pixels, octets = edx (RLE8) ou (edx+1)/2 (RLE4),
    ; bourrage a la frontiere de mot
    mov [rbp-224],rdx             ; n restant
    mov rax,rdx
    cmp qword [rbp-72],8
    je .absbytes
    inc rax
    shr rax,1
.absbytes:
    mov [rbp-232],rax             ; octets de donnees
    mov rcx,rax
    and rcx,1
    add rcx,rax
    add rcx,[rbp-200]
    cmp rcx,[rbp-24]
    ja .rletrunc                  ; absolu tronque
    mov qword [rbp-240],0         ; i absolu
.absloop:
    mov rax,[rbp-240]
    cmp rax,[rbp-224]
    jae .absdone
    cmp qword [rbp-72],8
    je .abs8
    mov rax,[rbp-240]
    shr rax,1
    add rax,[rbp-200]
    add rax,[rbp-16]
    movzx eax,byte [rax]
    test qword [rbp-240],1
    jnz .abslo
    shr eax,4
    jmp .absput
.abslo:
    and eax,15
    jmp .absput
.abs8:
    mov rax,[rbp-200]
    add rax,[rbp-240]
    add rax,[rbp-16]
    movzx eax,byte [rax]
.absput:
    call BmpRlePut
    inc qword [rbp-184]
    inc qword [rbp-240]
    jmp .absloop
.absdone:
    mov rax,[rbp-232]
    mov rcx,rax
    and rcx,1
    add rax,rcx
    add [rbp-200],rax
    jmp .rleloop
.rlerun:
    mov [rbp-224],rax             ; n restant
    mov [rbp-232],rdx             ; valeur (index ou paire de nibbles)
    mov qword [rbp-240],0         ; i run (parite RLE4)
.runloop:
    cmp qword [rbp-224],0
    je .rleloop
    cmp qword [rbp-72],8
    je .run8
    mov eax,[rbp-232]
    test qword [rbp-240],1
    jnz .runlo
    shr eax,4
    jmp .runput
.runlo:
    and eax,15
    jmp .runput
.run8:
    mov eax,[rbp-232]
.runput:
    call BmpRlePut
    inc qword [rbp-184]
    inc qword [rbp-240]
    dec qword [rbp-224]
    jmp .runloop
.rleeol:
    mov qword [rbp-184],0
    inc qword [rbp-192]
    jmp .rleloop
.rledelta:
    mov rax,[rbp-200]
    add rax,2
    cmp rax,[rbp-24]
    ja .rletrunc
    mov rcx,[rbp-16]
    add rcx,[rbp-200]
    movzx eax,byte [rcx]
    add [rbp-184],rax
    movzx eax,byte [rcx+1]
    add [rbp-192],rax
    add qword [rbp-200],2
    jmp .rleloop
.rletrunc:
    ; tronque : accepte seulement si deja complet
    mov rax,[rbp-208]
    cmp rax,[rbp-216]
    jae .ok
    jmp .fail
.rleend:
    mov rax,[rbp-208]
    cmp rax,[rbp-216]
    jae .ok
    mov rax,[rbp-192]
    cmp rax,[rbp-56]
    jae .ok                       ; EOL au-dela de la derniere ligne
    jmp .fail
.ok:
    mov eax,1
    jmp .ret
.outsmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    jmp .ret
.worksmall:
    mov rax,[rbp-32]
    mov byte [rax+INF_DETAIL],17
    mov qword [rax+INF_WORKNEED],1024
    mov eax,3
    jmp .ret
.fail:
    xor eax,eax
.ret:
    add rsp,280
    pop rdi
    pop rbp
    ret
; Note locaux : [rbp-8]=rdi sauvegarde, -16 buf, -24 len, -32 info,
; -40 thumb, -48 w, -56 h, -64 topdown, -72 bpp, -80 comp, -88 dataOff,
; -96 dibSize, -104 clrUsed/palCount, -112 palStart, -120 taille entree
; palette, -128 outPtr, -136 workPtr, -144 stride/palMax, -152..-176
; masques R/G/B/A, -184 total puis x RLE, -192 y, -200 srcRow/pos flux,
; -208 dstRow/ecrits, -216 x brut/total RLE, -224..-240 temporaires.
; BmpRlePut (cadre partage) lit -48 w, -56 h, -64 topdown, -128 out,
; -136 palette, -184 x, -192 y, -208 ecrits.
