; ============================================================================
; anieps.inc - IAF variante RLE, ANI/ICO/CUR, EPS DOS (apercu TIFF), TIFF
; 100% assembleur maison, Haswell x86-64, aucune librairie, aucun appel
; Windows : fonctions pures memoire -> BGRA, meme ABI que decoders.inc
; (rcx=buf, rdx=len, r8d=thumbSize, r9=info ; retour 1 ok, 0 echec,
; 2 outCap insuffisant, 3 workCap insuffisant). Inclure APRES decoders.inc
; (BudgetInit/BudgetCharge/INF_* et DecodePngNative pour les icones PNG).
;
; Retro-ingenierie 2026-12-24 sur les fichiers de Jerome :
; - IAF "The Maid's Story" (IT023 74x96, MDEV0204 400x240, tb0000 640x480) :
;   meme en-tete 12 octets que la variante LZSS Okumura (8 zeros + dword),
;   mais bit 31 du dword pose : taille decompressee = dword & 0x7FFFFFFF,
;   charge utile = paires RLE (valeur u8, compteur u8), somme des compteurs
;   exactement la taille declaree, contenu = BMP 8bpp palette 256.
;   Bit 31 absent = LZSS historique (hiv007.iaf), inchange.
; - ANI Coca-Cola_wait.ani : RIFF/ACON, anih 12 frames, rate, LIST fram
;   de 12 chunks icon = CUR 32x32 4bpp (DIB hauteur doublee XOR+AND).
;   Premiere frame seulement (vignette).
; - EPS mclogo.eps : en-tete DOS EPS C5 D0 D3 C6, PS a 32 (726567 o),
;   aucun WMF, apercu TIFF a 726599 (312379 o) : TIFF little-endian
;   607x240, palette (photometric 3), SPP=2 (index + alpha associe,
;   ExtraSamples=1), 1 strip non compresse de 607*240*2 o, ColorMap
;   768 SHORT (R puis G puis B, 16 bits -> >>8).
; Detail (info+64) : 36 ANI/ICO/CUR, 37 EPS/TIFF, contexte<<8 ;
; 33 budget (BudgetCharge), 16 outCap, comme les autres decodeurs.
; ============================================================================

; IafRleExpand(rcx=src, rdx=srcLen, r8=out, r9=outSize) -> eax 1/0
; Paires (valeur, compteur). Exact : sortie pleine et source consommee
; (un reliquat de zeros de padding est tolere). Compteur 0 refuse,
; depassement de sortie refuse. Preserve tout sauf rax,rcx,rdx,r8,r9,r10,r11.
IafRleExpand:
    push rdi
    push rbp
    mov rbp,rsp
    sub rsp,48
    mov [rbp-8],rcx               ; src
    mov [rbp-16],rdx              ; srcLen
    mov [rbp-24],r8               ; out
    mov [rbp-32],r9               ; outSize
    mov qword [rbp-40],0          ; pos src
    mov qword [rbp-48],0          ; pos out
.loop:
    mov rax,[rbp-48]
    cmp rax,[rbp-32]
    jae .full
    mov rax,[rbp-40]
    add rax,2
    cmp rax,[rbp-16]
    ja .fail                      ; source epuisee, sortie incomplete
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx eax,byte [rcx+1]        ; compteur
    test eax,eax
    jz .fail
    add rax,[rbp-48]
    cmp rax,[rbp-32]
    ja .fail                      ; depassement sortie
    movzx eax,byte [rcx]          ; valeur
    movzx ecx,byte [rcx+1]        ; compteur -> rcx pour rep stosb
    mov rdi,[rbp-24]
    add rdi,[rbp-48]
    add [rbp-48],rcx
    rep stosb
    add qword [rbp-40],2
    jmp .loop
.full:
    ; reliquat source : zeros uniquement (padding), sinon refuse
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .ok
    mov rcx,[rbp-8]
    cmp byte [rcx+rax],0
    jne .fail
    inc qword [rbp-40]
    jmp .full
.ok:
    mov eax,1
    leave
    pop rdi
    ret
.fail:
    xor eax,eax
    leave
    pop rdi
    ret

; ---------------------------------------------------------------- ICO/CUR
; IconDecode(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax 1/0/2
; Repertoire ICO (type 1) / CUR (type 2) : entree de plus grande surface
; (a egalite plus grand bpp pour ICO), DIB hauteur doublee XOR + masque
; AND 1bpp, bpp 1/4/8 palette, 24, 32 (alpha si un alpha non nul existe,
; sinon opaque ; bit AND=1 -> alpha 0). Entree PNG (icones 256) deleguee
; a DecodePngNative, meme ABI/info/budget.
IconDecode:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9               ; info
    mov [rbp-192],r8              ; thumb
    mov rax,r9
    mov dword [rax+INF_DETAIL],36
    cmp rdx,6
    jb .fail
    cmp word [rcx],0
    jne .fail
    movzx eax,word [rcx+2]
    cmp eax,1
    je .typeok
    cmp eax,2
    jne .fail
.typeok:
    mov [rbp-200],rax             ; type 1 ICO / 2 CUR
    movzx eax,word [rcx+4]
    test eax,eax
    jz .fail
    cmp eax,1024
    ja .fail
    mov [rbp-32],rax              ; count
    lea rax,[rax*8]
    lea rax,[rax*2+6]             ; 6 + count*16
    cmp rax,rdx
    ja .fail
    mov qword [rbp-40],-1         ; best idx
    mov qword [rbp-48],0          ; best area
    mov qword [rbp-56],0          ; best bpp
    mov qword [rbp-208],0         ; i
.sel:
    mov rax,[rbp-208]
    cmp rax,[rbp-32]
    jae .seldone
    shl rax,4
    add rax,6
    add rax,[rbp-8]
    mov [rbp-64],rax              ; entry
    mov eax,[rax+8]               ; bytesInRes
    mov [rbp-80],rax
    mov rax,[rbp-64]
    mov eax,[rax+12]              ; offset
    mov [rbp-72],rax
    cmp qword [rbp-80],8
    jb .selnext
    mov rax,[rbp-72]
    add rax,[rbp-80]
    cmp rax,[rbp-16]
    ja .selnext
    cmp qword [rbp-72],6
    jb .selnext                   ; image dans le repertoire : refuse
    mov rax,[rbp-64]
    movzx eax,byte [rax]          ; w (0=256)
    test eax,eax
    jnz .wok
    mov eax,256
.wok:
    mov [rbp-88],rax
    mov rax,[rbp-64]
    movzx eax,byte [rax+1]
    test eax,eax
    jnz .hok
    mov eax,256
.hok:
    imul rax,[rbp-88]             ; area
    cmp rax,[rbp-48]
    jb .selnext
    ja .take
    cmp qword [rbp-200],1
    jne .selnext                  ; CUR : +6 = hotspotY, pas un bpp
    mov rax,[rbp-64]
    movzx eax,word [rax+6]
    cmp rax,[rbp-56]
    jbe .selnext
.take:
    mov rax,[rbp-88]
    mov rcx,[rbp-64]
    movzx ecx,byte [rcx+1]
    test ecx,ecx
    jnz .takeh
    mov ecx,256
.takeh:
    imul rax,rcx
    mov [rbp-48],rax
    mov rax,[rbp-208]
    mov [rbp-40],rax
    mov rax,[rbp-64]
    movzx eax,word [rax+6]
    mov [rbp-56],rax
.selnext:
    inc qword [rbp-208]
    jmp .sel
.seldone:
    cmp qword [rbp-40],-1
    je .fail
    mov rax,[rbp-40]
    shl rax,4
    add rax,6
    add rax,[rbp-8]
    mov [rbp-64],rax
    mov eax,[rax+8]
    mov [rbp-80],rax              ; imgBytes
    mov rax,[rbp-64]
    mov eax,[rax+12]
    mov [rbp-72],rax              ; imgOff
    mov rcx,[rbp-8]
    add rcx,[rbp-72]              ; image
    cmp qword [rbp-80],8
    jb .fail
    cmp dword [rcx],0x474E5089    ; PNG
    jne .dib
    mov rdx,[rbp-80]
    mov r8,[rbp-192]
    mov r9,[rbp-24]
    call DecodePngNative
    leave
    ret
.dib:
    cmp qword [rbp-80],40
    jb .fail
    mov eax,[rcx]                 ; biSize
    cmp eax,40
    jb .fail
    cmp rax,[rbp-80]
    ja .fail
    mov [rbp-216],rax             ; biSize
    mov eax,[rcx+4]               ; biWidth (signe)
    test eax,eax
    jle .fail
    cmp eax,4096
    ja .fail
    mov [rbp-88],rax              ; W
    mov eax,[rcx+8]               ; biHeight signe, double (XOR+AND)
    mov qword [rbp-160],0         ; topDown
    test eax,eax
    jg .hpos
    neg eax
    mov qword [rbp-160],1
.hpos:
    test eax,1
    jnz .fail                     ; hauteur impaire : pas un DIB icone
    shr eax,1
    test eax,eax
    jz .fail
    cmp eax,4096
    ja .fail
    mov [rbp-96],rax              ; H
    mov rax,[rbp-88]
    imul rax,[rbp-96]
    cmp rax,67108864
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-72]
    cmp word [rcx+12],1           ; planes
    jne .fail
    movzx eax,word [rcx+14]       ; bpp
    mov [rbp-104],rax
    cmp eax,1
    je .bppok
    cmp eax,4
    je .bppok
    cmp eax,8
    je .bppok
    cmp eax,24
    je .bppok
    cmp eax,32
    jne .fail
.bppok:
    cmp dword [rcx+16],0          ; compression BI_RGB seulement
    jne .fail
    mov rax,[rbp-24]
    mov edx,[rbp-88]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-96]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_FMT],'I'
    mov edx,[rbp-104]
    shl edx,8
    or edx,36
    mov [rax+INF_DETAIL],edx      ; 36 | bpp<<8
    mov rax,[rbp-88]
    imul rax,[rbp-96]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    mov rcx,[rbp-24]
    mov rdx,[rbp-88]
    imul rdx,[rbp-96]
    shr rdx,2
    add rdx,4096
    call BudgetCharge
    test eax,eax
    jz .fail
    ; palette
    mov qword [rbp-120],0         ; palCount
    cmp qword [rbp-104],8
    ja .palnone
    mov rcx,[rbp-8]
    add rcx,[rbp-72]
    mov eax,[rcx+32]              ; clrUsed
    test eax,eax
    jnz .palcnt
    mov ecx,[rbp-104]
    mov eax,1
    shl eax,cl
.palcnt:
    cmp eax,256
    ja .fail
    mov [rbp-120],rax
.palnone:
    mov rax,[rbp-72]
    add rax,[rbp-216]
    mov [rbp-112],rax             ; palette offset (dans buf)
    mov rax,[rbp-120]
    shl rax,2
    add rax,[rbp-112]
    mov [rbp-128],rax             ; xor offset
    ; stride XOR = ((W*bpp+31)/32)*4 ; stride AND = ((W+31)/32)*4
    mov rax,[rbp-88]
    imul rax,[rbp-104]
    add rax,31
    shr rax,5
    shl rax,2
    mov [rbp-144],rax
    mov rax,[rbp-88]
    add rax,31
    shr rax,5
    shl rax,2
    mov [rbp-152],rax
    mov rax,[rbp-144]
    imul rax,[rbp-96]
    add rax,[rbp-128]
    mov [rbp-136],rax             ; and offset (provisoire)
    mov rcx,[rbp-72]
    add rcx,[rbp-80]              ; fin image
    cmp rax,rcx
    ja .fail                      ; XOR tronque
    mov rax,[rbp-152]
    imul rax,[rbp-96]
    add rax,[rbp-136]
    cmp rax,rcx
    jbe .andok
    mov rax,[rbp-136]
    cmp rax,rcx
    jne .fail                     ; AND partiel : refuse
    mov qword [rbp-136],0         ; AND absent (32bpp alpha seul)
.andok:
    ; alpha 32bpp : un alpha non nul quelque part ?
    mov qword [rbp-168],0
    cmp qword [rbp-104],32
    jne .pixels
    xor r10d,r10d
.ascan:
    cmp r10,[rbp-96]
    jae .pixels
    mov rax,r10
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    xor r11d,r11d
.ascanx:
    cmp r11,[rbp-88]
    jae .ascannext
    cmp byte [rax+r11*4+3],0
    jne .alphayes
    inc r11
    jmp .ascanx
.ascannext:
    inc r10
    jmp .ascan
.alphayes:
    mov qword [rbp-168],1
.pixels:
    mov qword [rbp-176],0         ; y
.yloop:
    mov rax,[rbp-176]
    cmp rax,[rbp-96]
    jae .done
    cmp qword [rbp-160],0
    jne .srcrow
    mov rax,[rbp-96]
    dec rax
    sub rax,[rbp-176]
.srcrow:
    mov [rbp-224],rax             ; ligne source
    mov qword [rbp-184],0         ; x
.xloop:
    mov rax,[rbp-184]
    cmp rax,[rbp-88]
    jae .ynext
    ; --- valeur XOR -> edx BGRA
    cmp qword [rbp-104],32
    je .px32
    cmp qword [rbp-104],24
    je .px24
    cmp qword [rbp-104],8
    je .px8
    cmp qword [rbp-104],4
    je .px4
    ; 1bpp, MSB d'abord
    mov rax,[rbp-224]
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    mov rcx,[rbp-184]
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,[rbp-184]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    jmp .pal
.px4:
    mov rax,[rbp-224]
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    mov rcx,[rbp-184]
    shr rcx,1
    movzx eax,byte [rax+rcx]
    test qword [rbp-184],1
    jnz .px4lo
    shr eax,4
.px4lo:
    and eax,15
    jmp .pal
.px8:
    mov rax,[rbp-224]
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    add rax,[rbp-184]
    movzx eax,byte [rax]
.pal:
    cmp rax,[rbp-120]
    jae .palblack
    mov rcx,[rbp-112]
    add rcx,[rbp-8]
    mov edx,[rcx+rax*4]           ; palette B,G,R,res
    or edx,0xFF000000
    jmp .mask
.palblack:
    mov edx,0xFF000000
    jmp .mask
.px24:
    mov rax,[rbp-224]
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    mov rcx,[rbp-184]
    lea rcx,[rcx+rcx*2]
    movzx edx,byte [rax+rcx]
    movzx r10d,byte [rax+rcx+1]
    shl r10d,8
    or edx,r10d
    movzx r10d,byte [rax+rcx+2]
    shl r10d,16
    or edx,r10d
    or edx,0xFF000000
    jmp .mask
.px32:
    mov rax,[rbp-224]
    imul rax,[rbp-144]
    add rax,[rbp-128]
    add rax,[rbp-8]
    mov rcx,[rbp-184]
    mov edx,[rax+rcx*4]
    cmp qword [rbp-168],0
    jne .mask
    or edx,0xFF000000             ; alpha tous zero : opaque
.mask:
    cmp qword [rbp-136],0
    je .store
    mov rax,[rbp-224]
    imul rax,[rbp-152]
    add rax,[rbp-136]
    add rax,[rbp-8]
    mov rcx,[rbp-184]
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,[rbp-184]
    and ecx,7
    mov r10d,7
    sub r10d,ecx
    mov ecx,r10d
    shr eax,cl
    and eax,1
    jz .store
    and edx,0x00FFFFFF            ; AND=1 : transparent
.store:
    mov rax,[rbp-176]
    imul rax,[rbp-88]
    add rax,[rbp-184]
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_OUTPTR]
    mov [rcx+rax*4],edx
    inc qword [rbp-184]
    jmp .xloop
.ynext:
    inc qword [rbp-176]
    jmp .yloop
.done:
    mov eax,1
    leave
    ret
.outsmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; ---------------------------------------------------------------- TIFF
; TiffRd16(rcx=ptr, rdx=bigEndian) -> rax ; TiffRd32 idem. Scratch rax,rcx.
TiffRd16:
    movzx eax,word [rcx]
    test rdx,rdx
    jz .done
    xchg al,ah
    movzx eax,ax
.done:
    ret
TiffRd32:
    mov eax,[rcx]
    test rdx,rdx
    jz .done
    bswap eax
.done:
    ret

; TiffVal(rcx=base, rdx=len, r8=entry, r9=index, [rsp+32]=bigEndian)
; -> rax valeur (BYTE/SHORT/LONG) ou -1 si type/index/bornes invalides.
; Preserve rbx,rsi,rdi,r12-r15.
TiffVal:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax              ; bigEndian
    lea rcx,[r8+2]
    mov rdx,rax
    call TiffRd16
    mov [rbp-48],rax              ; type
    cmp eax,1
    je .sz1
    cmp eax,3
    je .sz2
    cmp eax,4
    je .sz4
    jmp .fail
.sz1:
    mov qword [rbp-56],1
    jmp .cnt
.sz2:
    mov qword [rbp-56],2
    jmp .cnt
.sz4:
    mov qword [rbp-56],4
.cnt:
    mov rcx,[rbp-24]
    add rcx,4
    mov rdx,[rbp-40]
    call TiffRd32
    cmp [rbp-32],rax
    jae .fail                     ; index >= count
    imul rax,[rbp-56]             ; total octets
    cmp rax,4
    ja .indirect
    mov rax,[rbp-24]
    add rax,8                     ; valeur inline
    jmp .ptr
.indirect:
    mov rcx,[rbp-24]
    add rcx,8
    mov rdx,[rbp-40]
    call TiffRd32                 ; offset
    mov rcx,rax
    mov rax,[rbp-24]
    ; total recalcule : count*size
    push rcx
    lea rcx,[rax+4]
    mov rdx,[rbp-40]
    call TiffRd32
    imul rax,[rbp-56]
    pop rcx
    add rax,rcx
    cmp rax,[rbp-16]
    ja .fail
    mov rax,[rbp-8]
    add rax,rcx
.ptr:
    mov rcx,[rbp-32]
    imul rcx,[rbp-56]
    add rax,rcx                   ; ptr element
    cmp qword [rbp-56],1
    je .rd1
    cmp qword [rbp-56],2
    je .rd2
    mov rcx,rax
    mov rdx,[rbp-40]
    call TiffRd32
    leave
    ret
.rd2:
    mov rcx,rax
    mov rdx,[rbp-40]
    call TiffRd16
    leave
    ret
.rd1:
    movzx eax,byte [rax]
    leave
    ret
.fail:
    mov rax,-1
    leave
    ret

; PackBitsDecode(rcx=src, rdx=srcLen, r8=dst, r9=dstLen) -> eax 1/0
; En-tete signe n : 0..127 copie n+1, -127..-1 repete 1-n fois, -128 nop.
; Exact : dst plein (reliquat src ignore, borne par srcLen).
PackBitsDecode:
    push rbp
    mov rbp,rsp
    sub rsp,48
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
    xor r10d,r10d
.copy:
    cmp r10,rax
    jae .copydone
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    movzx ecx,byte [rcx+r10]
    mov rdx,[rbp-24]
    add rdx,[rbp-48]
    mov [rdx+r10],cl
    inc r10
    jmp .copy
.copydone:
    add [rbp-40],rax
    add [rbp-48],rax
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
    xor r10d,r10d
.reploop:
    cmp r10,rax
    jae .repdone
    mov rdx,[rbp-24]
    add rdx,[rbp-48]
    mov [rdx+r10],cl
    inc r10
    jmp .reploop
.repdone:
    add [rbp-48],rax
    jmp .loop
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; TiffDecode(rcx=buf, rdx=len, r9=info) -> eax 1/0/2/3
; Sous-ensemble apercu EPS / TIFF simple : II ou MM, IFD0, strips,
; compression 1 ou PackBits 32773, planar 1, photometric 0/1 gris,
; 2 RGB, 3 palette ; bps 1/4 (spp=1), 8, 16 (>>8, hors palette) ;
; spp 1..4, sample alpha en dernier si spp excedentaire (index+alpha
; de mclogo.eps : spp=2). LZW/JPEG/tuiles/planar 2 : refus detail 37.
TiffDecode:
    push rbp
    mov rbp,rsp
    sub rsp,512
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    mov rax,r9
    mov dword [rax+INF_DETAIL],37
    cmp rdx,8
    jb .fail
    mov qword [rbp-32],0          ; bigEndian
    cmp word [rcx],0x4949         ; "II"
    je .endian
    cmp word [rcx],0x4D4D         ; "MM"
    jne .fail
    mov qword [rbp-32],1
.endian:
    lea rcx,[rcx+2]
    mov rdx,[rbp-32]
    call TiffRd16
    cmp eax,42
    jne .fail
    mov rcx,[rbp-8]
    add rcx,4
    mov rdx,[rbp-32]
    call TiffRd32
    mov [rbp-40],rax              ; IFD offset
    add rax,2
    cmp rax,[rbp-16]
    ja .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    mov rdx,[rbp-32]
    call TiffRd16
    test eax,eax
    jz .fail
    cmp eax,512
    ja .fail
    mov [rbp-48],rax              ; nEntries
    mov rax,[rbp-40]
    mov rcx,[rbp-48]
    lea rcx,[rcx*8]
    lea rcx,[rcx+rcx*2]           ; n*12... (n*8 + n*4)
    ; correction : rcx = n*8, il faut n*12 = n*8+n*4
    mov rcx,[rbp-48]
    shl rcx,3
    mov rdx,[rbp-48]
    shl rdx,2
    add rcx,rdx
    add rax,2
    add rax,rcx
    cmp rax,[rbp-16]
    ja .fail
    ; defauts / entrees absentes = 0
    xor eax,eax
    mov [rbp-120],rax             ; stripOffsets entry
    mov [rbp-128],rax             ; stripByteCounts entry
    mov [rbp-144],rax             ; colorMap entry
    mov qword [rbp-336],0         ; W entry
    mov qword [rbp-344],0         ; H entry
    mov qword [rbp-352],0         ; bps entry
    mov qword [rbp-360],0         ; comp entry
    mov qword [rbp-368],0         ; photo entry
    mov qword [rbp-376],0         ; spp entry
    mov qword [rbp-384],0         ; planar entry
    mov qword [rbp-392],0         ; rowsPerStrip entry
    mov qword [rbp-400],0         ; orientation entry
    mov qword [rbp-408],0         ; i
.tagloop:
    mov rax,[rbp-408]
    cmp rax,[rbp-48]
    jae .tagdone
    imul rax,12
    add rax,2
    add rax,[rbp-40]
    add rax,[rbp-8]
    mov [rbp-416],rax             ; entry
    mov rcx,rax
    mov rdx,[rbp-32]
    call TiffRd16                 ; tag
    cmp eax,256
    je .t_w
    cmp eax,257
    je .t_h
    cmp eax,258
    je .t_bps
    cmp eax,259
    je .t_comp
    cmp eax,262
    je .t_photo
    cmp eax,273
    je .t_stripoff
    cmp eax,277
    je .t_spp
    cmp eax,278
    je .t_rps
    cmp eax,279
    je .t_stripcnt
    cmp eax,284
    je .t_planar
    cmp eax,320
    je .t_cmap
    cmp eax,274
    je .t_orient
    jmp .tagnext
.t_w:
    mov rax,[rbp-416]
    mov [rbp-336],rax
    jmp .tagnext
.t_h:
    mov rax,[rbp-416]
    mov [rbp-344],rax
    jmp .tagnext
.t_bps:
    mov rax,[rbp-416]
    mov [rbp-352],rax
    jmp .tagnext
.t_comp:
    mov rax,[rbp-416]
    mov [rbp-360],rax
    jmp .tagnext
.t_photo:
    mov rax,[rbp-416]
    mov [rbp-368],rax
    jmp .tagnext
.t_stripoff:
    mov rax,[rbp-416]
    mov [rbp-120],rax
    jmp .tagnext
.t_spp:
    mov rax,[rbp-416]
    mov [rbp-376],rax
    jmp .tagnext
.t_rps:
    mov rax,[rbp-416]
    mov [rbp-392],rax
    jmp .tagnext
.t_stripcnt:
    mov rax,[rbp-416]
    mov [rbp-128],rax
    jmp .tagnext
.t_planar:
    mov rax,[rbp-416]
    mov [rbp-384],rax
    jmp .tagnext
.t_cmap:
    mov rax,[rbp-416]
    mov [rbp-144],rax
    jmp .tagnext
.t_orient:
    mov rax,[rbp-416]
    mov [rbp-400],rax
.tagnext:
    inc qword [rbp-408]
    jmp .tagloop
.tagdone:
    cmp qword [rbp-336],0
    je .fail
    cmp qword [rbp-344],0
    je .fail
    cmp qword [rbp-368],0
    je .fail
    cmp qword [rbp-120],0
    je .fail
    ; lecture scalaires via macro manuelle repetee : W
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-336]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-56],rax              ; W
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-344]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-64],rax              ; H
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-368]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-88],rax              ; photometric
    ; defauts
    mov qword [rbp-72],1          ; bps
    mov qword [rbp-80],1          ; compression
    mov qword [rbp-96],1          ; spp
    mov qword [rbp-104],1         ; planar
    mov rax,[rbp-64]
    mov [rbp-112],rax             ; rowsPerStrip = H
    mov qword [rbp-160],1         ; orientation
    cmp qword [rbp-352],0
    je .nbps
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-352]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-72],rax
.nbps:
    cmp qword [rbp-360],0
    je .ncomp
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-360]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-80],rax
.ncomp:
    cmp qword [rbp-376],0
    je .nspp
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-376]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-96],rax
.nspp:
    cmp qword [rbp-384],0
    je .nplanar
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-384]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-104],rax
.nplanar:
    cmp qword [rbp-392],0
    je .nrps
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-392]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    test rax,rax
    jz .nrps                      ; 0 = defaut H
    cmp eax,0xFFFFFFFF
    je .nrps
    mov [rbp-112],rax
.nrps:
    cmp qword [rbp-400],0
    je .norient
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-400]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-160],rax
.norient:
    ; validations
    cmp qword [rbp-56],0
    jle .fail
    cmp qword [rbp-56],65535
    ja .fail
    cmp qword [rbp-64],0
    jle .fail
    cmp qword [rbp-64],65535
    ja .fail
    mov rax,[rbp-56]
    imul rax,[rbp-64]
    cmp rax,67108864
    ja .fail
    cmp qword [rbp-160],1
    jne .fail                     ; orientation != 1 : refus explicite
    cmp qword [rbp-104],1
    jne .fail
    cmp qword [rbp-80],1
    je .compok
    cmp qword [rbp-80],32773
    jne .fail
.compok:
    cmp qword [rbp-96],1
    jb .fail
    cmp qword [rbp-96],4
    ja .fail
    cmp qword [rbp-72],1
    je .bpsok
    cmp qword [rbp-72],4
    je .bpsok
    cmp qword [rbp-72],8
    je .bpsok
    cmp qword [rbp-72],16
    jne .fail
.bpsok:
    cmp qword [rbp-72],8
    jae .combo
    cmp qword [rbp-96],1
    jne .fail                     ; bps 1/4 : spp=1 seulement
.combo:
    cmp qword [rbp-88],3
    je .palcombo
    cmp qword [rbp-88],2
    je .rgbcombo
    cmp qword [rbp-88],1
    jbe .graycombo
    jmp .fail
.palcombo:
    cmp qword [rbp-72],16
    je .fail
    cmp qword [rbp-96],2
    ja .fail
    cmp qword [rbp-144],0
    je .fail
    jmp .dims
.rgbcombo:
    cmp qword [rbp-72],8
    jb .fail
    cmp qword [rbp-96],3
    jb .fail
    jmp .dims
.graycombo:
    cmp qword [rbp-96],2
    ja .fail
.dims:
    mov rax,[rbp-24]
    mov edx,[rbp-56]
    mov [rax+INF_SRCW],edx
    mov [rax+INF_OUTW],edx
    mov edx,[rbp-64]
    mov [rax+INF_SRCH],edx
    mov [rax+INF_OUTH],edx
    mov dword [rax+INF_FMT],'T'
    mov edx,[rbp-88]
    shl edx,8
    or edx,37
    mov [rax+INF_DETAIL],edx      ; 37 | photometric<<8
    mov rax,[rbp-56]
    imul rax,[rbp-64]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
    mov rcx,[rbp-24]
    mov rdx,[rbp-56]
    imul rdx,[rbp-64]
    shr rdx,2
    add rdx,8192
    call BudgetCharge
    test eax,eax
    jz .fail
    ; rowBytes = ceil(W*spp*bps/8)
    mov rax,[rbp-56]
    imul rax,[rbp-96]
    imul rax,[rbp-72]
    add rax,7
    shr rax,3
    mov [rbp-184],rax
    ; nStrips = ceil(H/rps)
    mov rax,[rbp-64]
    add rax,[rbp-112]
    dec rax
    xor edx,edx
    div qword [rbp-112]
    mov [rbp-136],rax
    ; work : palette BGRA 1024 o si palette, strip PackBits derriere
    mov qword [rbp-328],0         ; offset strip dans work
    cmp qword [rbp-88],3
    jne .workchk
    mov qword [rbp-328],1024
.workchk:
    mov rax,[rbp-328]
    cmp qword [rbp-80],32773
    jne .workneed
    mov rcx,[rbp-112]
    cmp rcx,[rbp-64]
    jbe .rpsmin
    mov rcx,[rbp-64]
.rpsmin:
    imul rcx,[rbp-184]
    add rax,rcx
.workneed:
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_WORKSIZE]
    jbe .workok
    mov [rcx+INF_WORKNEED],rax
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    leave
    ret
.workok:
    ; preconversion palette
    cmp qword [rbp-88],3
    jne .strips
    mov ecx,[rbp-72]
    mov eax,1
    shl eax,cl
    mov [rbp-296],rax             ; cmapN
    ; count colormap >= 3*cmapN et type SHORT
    mov rcx,[rbp-144]
    add rcx,2
    mov rdx,[rbp-32]
    call TiffRd16
    cmp eax,3
    jne .fail
    mov rcx,[rbp-144]
    add rcx,4
    mov rdx,[rbp-32]
    call TiffRd32
    mov rcx,[rbp-296]
    lea rcx,[rcx+rcx*2]
    cmp rax,rcx
    jb .fail
    mov qword [rbp-408],0
.palloop:
    mov rax,[rbp-408]
    cmp rax,[rbp-296]
    jae .strips
    ; B = cmap[2N+i]>>8, G = cmap[N+i]>>8, R = cmap[i]>>8
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-144]
    mov r9,[rbp-408]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    shr eax,8
    mov [rbp-264],rax             ; R
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-144]
    mov r9,[rbp-296]
    add r9,[rbp-408]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    shr eax,8
    mov [rbp-272],rax             ; G
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-144]
    mov r9,[rbp-296]
    shl r9,1
    add r9,[rbp-408]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    shr eax,8                     ; B
    mov edx,[rbp-272]
    shl edx,8
    or eax,edx
    mov edx,[rbp-264]
    shl edx,16
    or eax,edx
    or eax,0xFF000000
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov rdx,[rbp-408]
    mov [rcx+rdx*4],eax
    inc qword [rbp-408]
    jmp .palloop
.strips:
    mov qword [rbp-192],0         ; strip idx
.striploop:
    mov rax,[rbp-192]
    cmp rax,[rbp-136]
    jae .done
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-120]
    mov r9,[rbp-192]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    mov [rbp-304],rax             ; strip offset
    cmp qword [rbp-128],0
    je .nocnt
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-128]
    mov r9,[rbp-192]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    mov [rbp-312],rax             ; strip bytes
    jmp .cntok
.nocnt:
    cmp qword [rbp-192],0
    jne .fail
    mov rax,[rbp-16]
    sub rax,[rbp-304]
    mov [rbp-312],rax
.cntok:
    mov rax,[rbp-304]
    cmp rax,[rbp-16]
    jae .fail
    add rax,[rbp-312]
    cmp rax,[rbp-16]
    ja .fail
    ; lignes du strip
    mov rax,[rbp-192]
    imul rax,[rbp-112]
    mov [rbp-200],rax             ; y0
    mov rcx,[rbp-64]
    sub rcx,rax
    cmp rcx,[rbp-112]
    jbe .rowsok
    mov rcx,[rbp-112]
.rowsok:
    mov [rbp-224],rcx             ; rows in strip
    mov rax,rcx
    imul rax,[rbp-184]            ; octets bruts requis
    mov [rbp-424],rax
    cmp qword [rbp-80],32773
    je .packbits
    cmp [rbp-312],rax
    jb .fail
    mov rax,[rbp-8]
    add rax,[rbp-304]
    mov [rbp-208],rax             ; strip ptr
    jmp .rows
.packbits:
    mov rcx,[rbp-8]
    add rcx,[rbp-304]
    mov rdx,[rbp-312]
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    add r8,[rbp-328]
    mov [rbp-208],r8
    mov r9,[rbp-424]
    call PackBitsDecode
    test eax,eax
    jz .fail
.rows:
    mov qword [rbp-432],0         ; row in strip
.rowloop:
    mov rax,[rbp-432]
    cmp rax,[rbp-224]
    jae .stripnext
    imul rax,[rbp-184]
    add rax,[rbp-208]
    mov [rbp-248],rax             ; row ptr
    mov qword [rbp-232],0         ; x
.xloop:
    mov rax,[rbp-232]
    cmp rax,[rbp-56]
    jae .rownext
    ; samples -> [rbp-264..-288]
    mov qword [rbp-440],0         ; s
.sloop:
    mov rax,[rbp-440]
    cmp rax,[rbp-96]
    jae .compose
    cmp qword [rbp-72],8
    je .s8
    cmp qword [rbp-72],16
    je .s16
    cmp qword [rbp-72],4
    je .s4
    ; 1 bit
    mov rax,[rbp-248]
    mov rcx,[rbp-232]
    shr rcx,3
    movzx eax,byte [rax+rcx]
    mov ecx,[rbp-232]
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    cmp qword [rbp-88],3
    je .sstore
    imul eax,255
    jmp .sstore
.s4:
    mov rax,[rbp-248]
    mov rcx,[rbp-232]
    shr rcx,1
    movzx eax,byte [rax+rcx]
    test qword [rbp-232],1
    jnz .s4lo
    shr eax,4
.s4lo:
    and eax,15
    cmp qword [rbp-88],3
    je .sstore
    imul eax,17
    jmp .sstore
.s8:
    mov rax,[rbp-232]
    imul rax,[rbp-96]
    add rax,[rbp-440]
    add rax,[rbp-248]
    movzx eax,byte [rax]
    jmp .sstore
.s16:
    mov rax,[rbp-232]
    imul rax,[rbp-96]
    add rax,[rbp-440]
    shl rax,1
    add rax,[rbp-248]
    mov rcx,rax
    mov rdx,[rbp-32]
    call TiffRd16
    shr eax,8
.sstore:
    mov rcx,[rbp-440]
    lea rdx,[rbp-480]
    mov [rdx+rcx*8],rax
    inc qword [rbp-440]
    jmp .sloop
.compose:
    cmp qword [rbp-88],3
    je .cpal
    cmp qword [rbp-88],2
    je .crgb
    ; gris
    mov eax,[rbp-480]
    cmp qword [rbp-88],0
    jne .grayok
    mov edx,255
    sub edx,eax
    mov eax,edx
.grayok:
    mov edx,eax
    shl edx,8
    or eax,edx
    mov edx,[rbp-480]
    cmp qword [rbp-88],0
    jne .gray2
    mov edx,255
    sub edx,[rbp-480]
.gray2:
    shl edx,16
    or eax,edx
    mov edx,0xFF000000
    cmp qword [rbp-96],2
    jb .alpha
    mov edx,[rbp-472]
    shl edx,24
    jmp .alpha
.crgb:
    mov eax,[rbp-464]             ; B (s2)
    mov edx,[rbp-472]             ; G (s1)
    shl edx,8
    or eax,edx
    mov edx,[rbp-480]             ; R (s0)
    shl edx,16
    or eax,edx
    mov edx,0xFF000000
    cmp qword [rbp-96],4
    jb .alpha
    mov edx,[rbp-456]             ; A (s3)
    shl edx,24
    jmp .alpha
.cpal:
    mov rax,[rbp-480]             ; index
    cmp rax,[rbp-296]
    jae .palblack
    mov rcx,[rbp-24]
    mov rcx,[rcx+INF_WORKPTR]
    mov eax,[rcx+rax*4]
    jmp .palalpha
.palblack:
    mov eax,0xFF000000
.palalpha:
    mov edx,0xFF000000
    cmp qword [rbp-96],2
    jb .alpha
    mov edx,[rbp-472]
    shl edx,24
.alpha:
    and eax,0x00FFFFFF
    or eax,edx
    mov rcx,[rbp-200]
    add rcx,[rbp-432]
    imul rcx,[rbp-56]
    add rcx,[rbp-232]
    mov rdx,[rbp-24]
    mov rdx,[rdx+INF_OUTPTR]
    mov [rdx+rcx*4],eax
    inc qword [rbp-232]
    jmp .xloop
.rownext:
    inc qword [rbp-432]
    jmp .rowloop
.stripnext:
    inc qword [rbp-192]
    jmp .striploop
.done:
    mov eax,1
    leave
    ret
.outsmall:
    mov rax,[rbp-24]
    mov byte [rax+INF_DETAIL],16
    mov eax,2
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; ---------------------------------------------------------------- dispatch
; DecodeAniEpsNative(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax 1/0/2/3
; RIFF/ACON (ANI, 1re frame), ICO/CUR, EPS DOS (apercu TIFF, fmt 'X'),
; TIFF nu (fmt 'T'). Voie appelant : 'I' (ANI/ICO) ou 'X' (EPS/TIFF)
; selon signature, decidee par main ; INF_FMT pose ici fait foi.
DecodeAniEpsNative:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-8]
    cmp qword [rbp-16],12
    jb .chkicon
    cmp dword [rcx],0x46464952    ; "RIFF"
    jne .chkicon
    cmp dword [rcx+8],0x4E4F4341  ; "ACON"
    je .ani
.chkicon:
    cmp qword [rbp-16],6
    jb .chkeps
    mov rcx,[rbp-8]
    cmp word [rcx],0
    jne .chkeps
    cmp word [rcx+2],1
    je .icon
    cmp word [rcx+2],2
    jne .chkeps
.icon:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call IconDecode
    leave
    ret
.chkeps:
    cmp qword [rbp-16],30
    jb .chktiff
    mov rcx,[rbp-8]
    cmp dword [rcx],0xC6D3D0C5    ; C5 D0 D3 C6 en memoire
    jne .chktiff
    ; en-tete DOS EPS 30 o : +4 PS off, +8 PS len, +12 WMF off,
    ; +16 WMF len, +20 TIFF off, +24 TIFF len, +28 checksum (FFFF,
    ; non impose : certains generateurs l'ecrivent faux)
    mov eax,[rcx+24]
    mov [rbp-48],rax              ; tiffLen
    mov eax,[rcx+20]
    mov [rbp-40],rax              ; tiffOff
    cmp qword [rbp-48],0
    je .epsnotiff
    mov rax,[rbp-40]
    cmp rax,[rbp-16]
    jae .fail37
    add rax,[rbp-48]
    cmp rax,[rbp-16]
    ja .fail37
    mov rcx,[rbp-8]
    add rcx,[rbp-40]
    mov rdx,[rbp-48]
    mov r9,[rbp-32]
    call TiffDecode
    test eax,eax
    jz .ret
    cmp eax,1
    jne .ret
    mov rcx,[rbp-32]
    mov dword [rcx+INF_FMT],'X'   ; EPS (apercu TIFF)
.ret:
    leave
    ret
.epsnotiff:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],37+(1<<8)  ; EPS sans apercu TIFF
    xor eax,eax
    leave
    ret
.chktiff:
    cmp qword [rbp-16],8
    jb .fail37
    mov rcx,[rbp-8]
    cmp word [rcx],0x4949
    je .tiff
    cmp word [rcx],0x4D4D
    jne .fail37
.tiff:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r9,[rbp-32]
    call TiffDecode
    leave
    ret
.fail37:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],37
    xor eax,eax
    leave
    ret
.ani:
    ; borne RIFF : min(len, 8+riffSize), riffSize >= 4
    mov rcx,[rbp-8]
    mov eax,[rcx+4]
    cmp eax,4
    jb .fail36
    add rax,8
    cmp rax,[rbp-16]
    jbe .riffend
    mov rax,[rbp-16]
.riffend:
    mov [rbp-56],rax              ; riffEnd
    mov qword [rbp-64],12         ; pos
    mov qword [rbp-72],0          ; iterations
.chunkloop:
    inc qword [rbp-72]
    cmp qword [rbp-72],100000
    ja .fail36
    mov rax,[rbp-64]
    add rax,8
    cmp rax,[rbp-56]
    ja .fail36                    ; aucune frame trouvee
    mov rcx,[rbp-32]
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-64]
    mov eax,[rcx+4]               ; chunk size
    mov [rbp-80],rax
    mov rax,[rbp-64]
    add rax,8
    mov [rbp-88],rax              ; body pos
    add rax,[rbp-80]
    cmp rax,[rbp-56]
    ja .fail36
    mov rcx,[rbp-8]
    add rcx,[rbp-64]
    cmp dword [rcx],0x6E6F6369    ; "icon"
    je .frame
    cmp dword [rcx],0x5453494C    ; "LIST"
    jne .chunknext
    cmp qword [rbp-80],4
    jb .chunknext
    mov rcx,[rbp-8]
    add rcx,[rbp-88]
    cmp dword [rcx],0x6D617266    ; "fram"
    jne .chunknext
    ; sous-chunks LIST fram
    mov rax,[rbp-88]
    add rax,4
    mov [rbp-96],rax              ; sub pos
    mov rax,[rbp-88]
    add rax,[rbp-80]
    mov [rbp-104],rax             ; sub end
.subloop:
    inc qword [rbp-72]
    cmp qword [rbp-72],100000
    ja .fail36
    mov rax,[rbp-96]
    add rax,8
    cmp rax,[rbp-104]
    ja .chunknext                 ; fram sans icon : continuer dehors
    mov rcx,[rbp-32]
    mov edx,64
    call BudgetCharge
    test eax,eax
    jz .fail
    mov rcx,[rbp-8]
    add rcx,[rbp-96]
    mov eax,[rcx+4]
    mov [rbp-112],rax             ; sub size
    mov rax,[rbp-96]
    add rax,8
    mov [rbp-120],rax             ; sub body
    add rax,[rbp-112]
    cmp rax,[rbp-104]
    ja .fail36
    mov rcx,[rbp-8]
    add rcx,[rbp-96]
    cmp dword [rcx],0x6E6F6369    ; "icon"
    je .subframe
    mov rax,[rbp-120]
    add rax,[rbp-112]
    mov rcx,[rbp-112]
    and rcx,1
    add rax,rcx
    mov [rbp-96],rax
    jmp .subloop
.subframe:
    mov rcx,[rbp-8]
    add rcx,[rbp-120]
    mov rdx,[rbp-112]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call IconDecode
    leave
    ret
.frame:
    mov rcx,[rbp-8]
    add rcx,[rbp-88]
    mov rdx,[rbp-80]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call IconDecode
    leave
    ret
.chunknext:
    mov rax,[rbp-88]
    add rax,[rbp-80]
    mov rcx,[rbp-80]
    and rcx,1
    add rax,rcx
    mov [rbp-64],rax
    jmp .chunkloop
.fail36:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],36
.fail:
    xor eax,eax
    leave
    ret
