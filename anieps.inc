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
; v42 formats3 (corpus Jerome 2026-12-24) : TIFF LZW (comp 5, MSB,
; early-change, sample.tiff 320x200), predictor 2 horizontal (bps
; 8/16), JPEG comp 7 strip unique via DecodeJpegNative (JPEGTables
; 347 + strip, blue-tiff-jpeg-comp.tif 512x512 YCbCr ; sortie a
; l'echelle JPEG selon thumb, comme la voie JPEG), EPS texte %!PS
; sans apercu DOS refuse detail 37|(2<<8) (sample-1.eps cairo DSC,
; aucun BeginPreview/BeginBinary), EPSI BeginPreview 37|(4<<8),
; BeginBinary/BeginData 37|(5<<8), DOS WMF seul 37|(3<<8), DOS sans
; apercu 37|(1<<8), echec JPEG-dans-TIFF 37|(7<<8).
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

; LzwTiffDecode(rcx=src, rdx=srcLen, r8=dst, r9=dstLen,
;   [rsp+32]=tables, [rsp+40]=info) -> eax 1/0
; LZW TIFF (comp 5) : codes MSB-first 9..12 bits, ClearCode 256,
; EOI 257, premier code libre 258, "early change" (largeur ++ des
; que nextCode atteint 2^largeur-1, verifie sur sample.tiff contre
; PIL/libtiff). Exact : dst plein (reliquat src ignore) ou EOI avec
; dst plein ; code > nextCode refuse, KwKwK (code==nextCode) gere,
; table pleine (4096) sans ajout jusqu'au prochain ClearCode.
; tables (work, 28672 o) : prefix i32[4096] @0, suffix u8[4096]
; @16384, pile u8[8192] @20480 (chaine max < 4096). BudgetCharge
; 65536 unites par tranche de 64 Kio produits.
LzwTiffDecode:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx               ; src
    mov [rbp-16],rdx              ; srcLen
    mov [rbp-24],r8               ; dst
    mov [rbp-32],r9               ; dstLen
    mov rax,[rbp+48]
    mov [rbp-40],rax              ; tables
    mov rax,[rbp+56]
    mov [rbp-48],rax              ; info
    mov qword [rbp-56],0          ; srcPos
    mov qword [rbp-64],0          ; bitBuf
    mov qword [rbp-72],0          ; bitCnt
    mov qword [rbp-80],0          ; outPos
    mov qword [rbp-88],258        ; nextCode
    mov qword [rbp-96],9          ; width
    mov qword [rbp-104],-1        ; prevCode
    mov qword [rbp-112],0         ; prevFirst
    mov qword [rbp-120],65536     ; prochain seuil budget
    ; prefix[i]=-1, suffix[i]=i pour i<256
    xor r10d,r10d
.init:
    cmp r10,256
    jae .loop
    mov rax,[rbp-40]
    mov dword [rax+r10*4],-1
    mov [rax+r10+16384],r10b
    inc r10
    jmp .init
.loop:
    mov rax,[rbp-80]
    cmp rax,[rbp-32]
    jae .ok                       ; dst plein : exact
    ; lire un code de [rbp-96] bits MSB
.refill:
    mov rax,[rbp-72]
    cmp rax,[rbp-96]
    jae .havbits
    mov rax,[rbp-56]
    cmp rax,[rbp-16]
    jae .fail                     ; src epuisee, dst incomplet
    mov rcx,[rbp-8]
    movzx eax,byte [rcx+rax]
    inc qword [rbp-56]
    mov rcx,[rbp-64]
    shl rcx,8
    or rcx,rax
    mov [rbp-64],rcx
    add qword [rbp-72],8
    jmp .refill
.havbits:
    mov rax,[rbp-72]
    sub rax,[rbp-96]              ; decalage
    mov [rbp-128],rax
    mov rcx,rax
    mov rax,[rbp-64]
    shr rax,cl
    mov ecx,[rbp-96]
    mov edx,1
    shl edx,cl
    dec edx                       ; masque width bits
    and eax,edx
    mov [rbp-136],rax             ; code
    mov rax,[rbp-128]
    mov [rbp-72],rax              ; bitCnt -= width
    mov ecx,eax
    mov edx,1
    shl edx,cl
    dec edx
    and [rbp-64],rdx              ; bitBuf masque aux bits restants
    cmp qword [rbp-136],256
    je .clear
    cmp qword [rbp-136],257
    je .eoi
    cmp qword [rbp-104],-1
    je .first
    mov rax,[rbp-136]
    cmp rax,[rbp-88]
    ja .fail                      ; code > nextCode : corrompu
    je .kwkwk
    ; entree normale : chaine code -> pile (inverse)
    mov qword [rbp-144],0         ; entryLen
    mov rax,[rbp-136]
    mov [rbp-152],rax             ; c
.chain:
    mov rax,[rbp-152]
    cmp rax,256
    jb .chainlast
    cmp qword [rbp-144],8192
    jae .fail
    mov rcx,[rbp-40]
    movzx edx,byte [rcx+rax+16384]
    mov rcx,[rbp-40]
    add rcx,20480
    add rcx,[rbp-144]
    mov [rcx],dl
    inc qword [rbp-144]
    mov rcx,[rbp-40]
    mov rax,[rbp-152]
    mov eax,[rcx+rax*4]           ; prefix (signe)
    movsxd rax,eax
    test rax,rax
    js .fail                      ; chaine cassee (ne doit pas arriver)
    mov [rbp-152],rax
    jmp .chain
.chainlast:
    cmp qword [rbp-144],8192
    jae .fail
    mov rcx,[rbp-40]
    add rcx,20480
    add rcx,[rbp-144]
    mov rax,[rbp-152]
    mov [rcx],al                  ; suffix[c]=c
    inc qword [rbp-144]
    mov rax,[rbp-152]
    mov [rbp-160],rax             ; entryFirst = dernier empile
    jmp .emit
.kwkwk:
    ; entree = chaine(prev) + prevFirst
    mov qword [rbp-144],0
    mov rax,[rbp-104]
    mov [rbp-152],rax
    jmp .chain                    ; .chainlast pose entryFirst=prevFirst
.first:
    cmp qword [rbp-136],256
    jae .fail                     ; premier code apres Clear >= 256
    mov qword [rbp-144],1
    mov rax,[rbp-136]
    mov [rbp-160],rax
    mov rcx,[rbp-40]
    mov [rcx+20480],al
.emit:
    ; borne sortie : entryLen (+1 si KwKwK) tient dans dst ?
    mov rax,[rbp-144]
    cmp qword [rbp-104],-1
    je .emitlen
    mov rcx,[rbp-136]
    cmp rcx,[rbp-88]
    jne .emitlen
    inc rax                       ; octet KwKwK supplementaire
.emitlen:
    mov [rbp-168],rax             ; total a emettre
    add rax,[rbp-80]
    cmp rax,[rbp-32]
    ja .fail                      ; depassement dst
    ; emettre pile a l'envers
    mov rax,[rbp-144]
    mov [rbp-176],rax             ; i = entryLen
.emitloop:
    cmp qword [rbp-176],0
    je .emitkw
    dec qword [rbp-176]
    mov rcx,[rbp-40]
    add rcx,20480
    add rcx,[rbp-176]
    movzx eax,byte [rcx]
    mov rcx,[rbp-24]
    add rcx,[rbp-80]
    mov [rcx],al
    inc qword [rbp-80]
    jmp .emitloop
.emitkw:
    cmp qword [rbp-104],-1
    je .added
    mov rax,[rbp-136]
    cmp rax,[rbp-88]
    jne .added
    mov rax,[rbp-112]             ; prevFirst
    mov rcx,[rbp-24]
    add rcx,[rbp-80]
    mov [rcx],al
    inc qword [rbp-80]
.added:
    ; ajout dictionnaire : prefix[next]=prev, suffix[next]=entryFirst
    cmp qword [rbp-104],-1
    je .noprev
    cmp qword [rbp-88],4096
    jae .noprev                   ; table pleine : attendre Clear
    mov rax,[rbp-40]
    mov rcx,[rbp-88]
    mov edx,[rbp-104]
    mov [rax+rcx*4],edx
    mov rdx,[rbp-160]
    mov [rax+rcx+16384],dl
    inc qword [rbp-88]
    ; early change : largeur ++ si nextCode >= 2^width-1
    cmp qword [rbp-96],12
    jae .noprev
    mov ecx,[rbp-96]
    mov eax,1
    shl eax,cl
    dec eax
    cmp [rbp-88],rax
    jb .noprev
    inc qword [rbp-96]
.noprev:
    mov rax,[rbp-136]
    mov [rbp-104],rax             ; prev = code
    mov rax,[rbp-160]
    mov [rbp-112],rax             ; prevFirst = entryFirst
    mov rax,[rbp-80]
    cmp rax,[rbp-120]
    jb .loop
    add qword [rbp-120],65536
    mov rcx,[rbp-48]
    mov edx,65536
    call BudgetCharge
    test eax,eax
    jz .fail
    jmp .loop
.clear:
    mov qword [rbp-88],258
    mov qword [rbp-96],9
    mov qword [rbp-104],-1
    jmp .loop
.eoi:
    mov rax,[rbp-80]
    cmp rax,[rbp-32]
    jne .fail                     ; EOI avant dst plein
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; TiffDecode(rcx=buf, rdx=len, r8d=thumb, r9=info) -> eax 1/0/2/3
; Sous-ensemble apercu EPS / TIFF simple : II ou MM, IFD0, strips,
; compression 1, LZW 5, JPEG 7 (strip unique, voir .jpegstrip) ou
; zlib Deflate 8/32946, PackBits 32773, predictor 1/2, planar 1, photometric 0/1 gris,
; 2 RGB, 3 palette, 6 YCbCr (JPEG seulement) ; bps 1/4 (spp=1), 8,
; 16 (>>8, hors palette) ; spp 1..4, sample alpha en dernier si spp
; excedentaire (index+alpha de mclogo.eps : spp=2).
; Tuiles/planar 2 : branche stricte TiffLayout78 (8/16 unsigned,
; gris/RGB et alpha non associe). Old-JPEG 6/predictor 3 : refus detail 37.
TiffDecode:
    xor r10d,r10d
TiffDecodeAt76:
    push rbp
    mov rbp,rsp
    sub rsp,1024
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r9
    mov [rbp-488],r8              ; thumb (voie JPEG comp 7)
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
    test r10,r10
    cmovnz rax,r10
    mov [rbp-40],rax              ; 0: IFD0; otherwise validated preview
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
    mov qword [rbp-448],0         ; predictor entry
    mov qword [rbp-504],0         ; JPEGTables entry
    mov qword [rbp-584],0         ; FillOrder entry
    mov qword [rbp-592],0         ; T4Options entry
    mov qword [rbp-600],0         ; T6Options entry
    mov qword [rbp-608],0         ; nonzero only for fax strips
    mov qword [rbp-616],0         ; tile width entry
    mov qword [rbp-624],0         ; tile height entry
    mov qword [rbp-632],0         ; tile offsets entry
    mov qword [rbp-640],0         ; tile byte counts entry
    mov qword [rbp-648],0         ; ExtraSamples entry
    mov qword [rbp-656],0         ; SampleFormat entry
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
    cmp eax,317
    je .t_predictor
    cmp eax,266
    je .t_fill77
    cmp eax,292
    je .t_t4opts77
    cmp eax,293
    je .t_t6opts77
    cmp eax,322
    je .t_twidth78
    cmp eax,323
    je .t_theight78
    cmp eax,324
    je .t_toffset78
    cmp eax,325
    je .t_tcount78
    cmp eax,338
    je .t_extra78
    cmp eax,339
    je .t_sample78
    cmp eax,347
    je .t_jpegtables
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
    jmp .tagnext
.t_predictor:
    mov rax,[rbp-416]
    mov [rbp-448],rax
    jmp .tagnext
.t_fill77:
    mov rcx,[rbp-416]
    mov [rbp-584],rcx
    jmp .tagnext
.t_t4opts77:
    mov rcx,[rbp-416]
    mov [rbp-592],rcx
    jmp .tagnext
.t_t6opts77:
    mov rcx,[rbp-416]
    mov [rbp-600],rcx
    jmp .tagnext
.t_twidth78:
    mov rax,[rbp-416]
    mov [rbp-616],rax
    jmp .tagnext
.t_theight78:
    mov rax,[rbp-416]
    mov [rbp-624],rax
    jmp .tagnext
.t_toffset78:
    mov rax,[rbp-416]
    mov [rbp-632],rax
    jmp .tagnext
.t_tcount78:
    mov rax,[rbp-416]
    mov [rbp-640],rax
    jmp .tagnext
.t_extra78:
    mov rax,[rbp-416]
    mov [rbp-648],rax
    jmp .tagnext
.t_sample78:
    mov rax,[rbp-416]
    mov [rbp-656],rax
    jmp .tagnext
.t_jpegtables:
    mov rax,[rbp-416]
    mov [rbp-504],rax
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
    mov rax,[rbp-616]
    or rax,[rbp-624]
    or rax,[rbp-632]
    or rax,[rbp-640]
    mov [rbp-704],rax            ; any tile tag -> dedicated layout
    test rax,rax
    jnz .newlayout78
    cmp qword [rbp-120],0
    je .fail
.newlayout78:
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
    mov qword [rbp-496],1         ; predictor defaut
    cmp qword [rbp-448],0
    je .npredictor
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-448]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    mov [rbp-496],rax
.npredictor:
    cmp qword [rbp-704],0
    jne TiffLayout78
    cmp qword [rbp-104],2
    je TiffLayout78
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
    mov rax,[rbp-80]
    sub rax,2
    cmp rax,2
    ja .notfax77
    cmp qword [rbp-72],1
    jne .fail
    cmp qword [rbp-96],1
    jne .fail
    cmp qword [rbp-88],1
    ja .fail
    cmp qword [rbp-496],1
    jne .fail
    cmp qword [rbp-128],0
    je .fail
    mov rax,[rbp-80]
    mov [rbp-608],rax
%macro FAX77OPTION 3
    mov r8,[rbp-%1]
    test r8,r8
    jz %%absent
    lea rcx,[r8+2]
    mov rdx,[rbp-32]
    call TiffRd16
    cmp eax,%2
    jne .fail
    mov rcx,[rbp-%1]
    add rcx,4
    call TiffRd32
    cmp eax,1
    jne .fail
    mov rcx,[rbp-%1]
    add rcx,8
    %if %2 = 3
    call TiffRd16
    %else
    call TiffRd32
    %endif
    jmp %%done
%%absent:
    mov eax,%3
%%done:
%endmacro
    FAX77OPTION 584,3,1
    cmp eax,1
    je .fillok77
    cmp eax,2
    jne .fail
    or dword [rbp-608],256
.fillok77:
    FAX77OPTION 592,4,0
    test eax,~5
    jnz .fail                     ; no uncompressed-mode extension
    test eax,eax
    jz .optsok77
    cmp qword [rbp-80],3
    jne .fail
    test eax,1
    jz .nomixed77
    or dword [rbp-608],512
.nomixed77:
    test eax,4
    jz .optsok77
    or dword [rbp-608],1024
.optsok77:
    FAX77OPTION 600,4,0
    test eax,eax
    jnz .fail
    jmp .compok
.notfax77:
    cmp qword [rbp-80],1
    je .compok
    cmp qword [rbp-80],5
    je .compok
    cmp qword [rbp-80],7
    je .compok
    cmp qword [rbp-80],8
    je .compok
    cmp qword [rbp-80],32946
    je .compok
    cmp qword [rbp-80],32773
    jne .fail
.compok:
    cmp qword [rbp-496],1
    je .predok
    cmp qword [rbp-496],2
    jne .fail                     ; predictor 3 (flottant) refuse
    cmp qword [rbp-80],7
    je .fail                      ; predictor + JPEG : incoherent
    cmp qword [rbp-72],8
    je .predok
    cmp qword [rbp-72],16
    jne .fail                     ; predictor 2 : bps 8/16 seulement
.predok:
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
    cmp qword [rbp-80],7
    jne .nojpegbps
    cmp qword [rbp-72],8
    jne .fail                     ; JPEG : bps 8 seulement
    cmp qword [rbp-96],1
    je .nojpegbps
    cmp qword [rbp-96],3
    jne .fail                     ; JPEG : spp 1 ou 3 (pas CMYK)
.nojpegbps:
    cmp qword [rbp-88],3
    je .palcombo
    cmp qword [rbp-88],2
    je .rgbcombo
    cmp qword [rbp-88],6
    je .ycbcrcombo
    cmp qword [rbp-88],1
    jbe .graycombo
    jmp .fail
.ycbcrcombo:
    cmp qword [rbp-80],7
    jne .fail                     ; YCbCr brut non gere, JPEG oui
    cmp qword [rbp-96],3
    jne .fail
    jmp .dims
.palcombo:
    cmp qword [rbp-80],7
    je .fail                      ; palette + JPEG : incoherent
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
    cmp qword [rbp-80],7
    je .nooutchk                  ; JPEG : outCap verifie a l'echelle
    mov rax,[rbp-56]
    imul rax,[rbp-64]
    shl rax,2
    mov rcx,[rbp-24]
    cmp rax,[rcx+INF_OUTCAP]
    ja .outsmall
.nooutchk:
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
    cmp qword [rbp-80],7
    je .jpegstrip
    ; work : palette BGRA 1024 o si palette, strip decode derriere
    ; (PackBits/LZW/predictor 2), tables LZW 28672 o derriere
    mov qword [rbp-328],0         ; offset strip dans work
    cmp qword [rbp-88],3
    jne .workchk
    mov qword [rbp-328],1024
.workchk:
    mov qword [rbp-544],0         ; stripBufSize
    cmp qword [rbp-608],0
    jne .needbuf
    cmp qword [rbp-80],8
    je .needbuf
    cmp qword [rbp-80],32946
    je .needbuf
    cmp qword [rbp-80],32773
    je .needbuf
    cmp qword [rbp-80],5
    je .needbuf
    cmp qword [rbp-496],2
    jne .workneed
.needbuf:
    mov rcx,[rbp-112]
    cmp rcx,[rbp-64]
    jbe .rpsmin
    mov rcx,[rbp-64]
.rpsmin:
    imul rcx,[rbp-184]
    mov [rbp-544],rcx
.workneed:
    mov rax,[rbp-328]
    add rax,[rbp-544]
    mov [rbp-536],rax             ; offset tables LZW dans work
    cmp qword [rbp-608],0
    je .notfaxwork77
    mov rcx,[rbp-56]
    lea rax,[rax+rcx*8+32]        ; two change arrays of width+4 uint32
    jmp .workneed2
.notfaxwork77:
    cmp qword [rbp-80],8
    je .deftables
    cmp qword [rbp-80],32946
    jne .testlzw
.deftables:
    add rax,8192                 ; separate inflate tables from palette and strip
    jmp .workneed2
.testlzw:
    cmp qword [rbp-80],5
    jne .workneed2
    add rax,28672
.workneed2:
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
    cmp qword [rbp-608],0
    jne .faxstrip77
    cmp qword [rbp-80],8
    je .deflate
    cmp qword [rbp-80],32946
    je .deflate
    cmp qword [rbp-80],32773
    je .packbits
    cmp qword [rbp-80],5
    je .lzw
    cmp [rbp-312],rax
    jb .fail
    cmp qword [rbp-496],2
    je .rawcopy                   ; predictor : ne pas muter la source
    mov rax,[rbp-8]
    add rax,[rbp-304]
    mov [rbp-208],rax             ; strip ptr
    jmp .rows
.rawcopy:
    mov rax,[rbp-24]
    mov rax,[rax+INF_WORKPTR]
    add rax,[rbp-328]
    mov [rbp-208],rax
    xor r10d,r10d
.rawcopyloop:
    cmp r10,[rbp-424]
    jae .predictor
    mov rax,[rbp-8]
    add rax,[rbp-304]
    movzx eax,byte [rax+r10]
    mov rcx,[rbp-208]
    mov [rcx+r10],al
    inc r10
    jmp .rawcopyloop
.faxstrip77:
    mov rcx,[rbp-8]
    add rcx,[rbp-304]
    mov rdx,[rbp-312]
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    mov r9,[rbp-224]
    mov [rbp-208],r8
    mov [rsp+56],rax
    mov rax,[rbp-536]
    add rax,r8
    mov [rsp+48],rax
    mov rax,[rbp-608]
    mov [rsp+40],rax
    mov rax,[rbp-56]
    mov [rsp+32],rax
    call FaxStrip77
    test eax,eax
    jz .fail
    jmp .rows
.deflate:
    ; Each strip contains its own complete RFC 1950 stream.
    mov rcx,[rbp-8]
    add rcx,[rbp-304]
    mov rdx,[rbp-312]
    cmp rdx,6
    jb .fail
    cmp byte [rcx],0x78
    ja .fail                      ; CM=8 checked by PcxPsdInflateStrict
    sub rdx,4
    mov eax,[rcx+rdx]
    bswap eax
    mov [rbp-576],eax
    mov rax,[rbp-24]
    mov [rsp+40],rax
    mov r8,[rax+INF_WORKPTR]
    mov rax,r8
    add rax,[rbp-536]
    mov [rsp+32],rax
    add r8,[rbp-328]
    mov [rbp-208],r8
    mov r9,[rbp-424]
    call PcxPsdInflateStrict
    test eax,eax
    jz .fail
    mov rcx,[rbp-208]
    mov rdx,[rbp-424]
    mov eax,1
    xor r8d,r8d
.adlerblock:
    mov r9d,5552                  ; NMAX for 32-bit accumulators
    cmp rdx,r9
    cmovb r9,rdx
    sub rdx,r9
.adlerbyte:
    movzx r10d,byte [rcx]
    inc rcx
    add eax,r10d
    add r8d,eax
    dec r9d
    jnz .adlerbyte
    mov r11,rdx
    mov r10d,65521
    xor edx,edx
    div r10d
    mov r9d,edx
    mov eax,r8d
    xor edx,edx
    div r10d
    mov r8d,edx
    mov eax,r9d
    mov rdx,r11
    test rdx,rdx
    jnz .adlerblock
    shl r8d,16
    or eax,r8d
    cmp eax,[rbp-576]
    jne .fail
    jmp .predictor
.lzw:
    mov rcx,[rbp-8]
    add rcx,[rbp-304]
    mov rdx,[rbp-312]
    mov rax,[rbp-24]
    mov r8,[rax+INF_WORKPTR]
    add r8,[rbp-328]
    mov [rbp-208],r8
    mov r9,[rbp-424]
    mov rax,[rbp-24]
    mov rax,[rax+INF_WORKPTR]
    add rax,[rbp-536]
    mov [rsp+32],rax              ; tables
    mov rax,[rbp-24]
    mov [rsp+40],rax              ; info (budget)
    call LzwTiffDecode
    test eax,eax
    jz .fail
    jmp .predictor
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
.predictor:
    cmp qword [rbp-496],2
    jne .rows
    ; predictor horizontal : sample += sample spp positions avant,
    ; par ligne du strip, bps 8 (octet) ou 16 (endian du fichier)
    mov qword [rbp-432],0         ; row in strip (reutilise)
.predrow:
    mov rax,[rbp-432]
    cmp rax,[rbp-224]
    jae .rows
    imul rax,[rbp-184]
    add rax,[rbp-208]
    mov [rbp-248],rax             ; row ptr
    cmp qword [rbp-72],16
    je .pred16
    mov r10,[rbp-96]              ; i = spp
    mov rcx,[rbp-56]
    imul rcx,[rbp-96]             ; W*spp octets
.pred8loop:
    cmp r10,rcx
    jae .prednext
    mov rax,[rbp-248]
    mov rdx,r10
    sub rdx,[rbp-96]
    movzx edx,byte [rax+rdx]
    add [rax+r10],dl
    inc r10
    jmp .pred8loop
.pred16:
    mov r10,[rbp-96]              ; i = spp (en samples)
    mov rcx,[rbp-56]
    imul rcx,[rbp-96]
.pred16loop:
    cmp r10,rcx
    jae .prednext
    mov rax,[rbp-248]
    mov rdx,r10
    sub rdx,[rbp-96]
    lea rcx,[rax+rdx*2]
    mov rdx,[rbp-32]
    call TiffRd16                 ; sample precedent (corrige)
    mov [rbp-568],rax
    mov rax,[rbp-248]
    lea rcx,[rax+r10*2]
    mov rdx,[rbp-32]
    call TiffRd16
    add rax,[rbp-568]
    cmp qword [rbp-32],0
    je .pred16le
    xchg al,ah
.pred16le:
    mov rcx,[rbp-248]
    mov [rcx+r10*2],ax
    inc r10
    mov rcx,[rbp-56]
    imul rcx,[rbp-96]
    jmp .pred16loop
.prednext:
    inc qword [rbp-432]
    jmp .predrow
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
    ; JPEG comp 7, strip unique seulement (chaque strip serait un
    ; JPEG de rowsPerStrip lignes : multi-strip refuse, detail 37).
    ; Sans JPEGTables : le strip est un JPEG complet, decode en
    ; place. Avec JPEGTables (347, DQT/DHT entre SOI/EOI) : flux
    ; assemble tables-sans-EOI + strip-sans-SOI (strip abrege sans
    ; SOI accepte tel quel) copie en FIN de work, workSize reduit
    ; d'autant pendant l'appel pour que les plans JPEG ne l'ecrasent
    ; pas ; rc3 -> workNeeded majore du flux assemble. Sortie a
    ; l'echelle DCT du decodeur JPEG selon thumb (outW/outH/scale
    ; poses par lui), srcW/srcH verifies contre l'IFD, fmt 'T'
    ; (l'appelant EPS repasse 'X'), detail 37|photometric<<8.
.jpegstrip:
    cmp qword [rbp-136],1
    jne .fail
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-120]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    mov [rbp-304],rax             ; strip offset
    cmp qword [rbp-128],0
    je .jnocnt
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-128]
    xor r9d,r9d
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call TiffVal
    cmp rax,-1
    je .fail
    mov [rbp-312],rax             ; strip bytes
    jmp .jcntok
.jnocnt:
    mov rax,[rbp-16]
    sub rax,[rbp-304]
    mov [rbp-312],rax
.jcntok:
    cmp qword [rbp-312],4
    jb .jfail
    mov rax,[rbp-304]
    cmp rax,[rbp-16]
    jae .jfail
    add rax,[rbp-312]
    cmp rax,[rbp-16]
    ja .jfail
    mov qword [rbp-512],0         ; tables ptr
    mov qword [rbp-520],0         ; tables len
    mov qword [rbp-552],0         ; assembled len (0 = en place)
    cmp qword [rbp-504],0
    je .jnotables
    mov rcx,[rbp-504]
    add rcx,2
    mov rdx,[rbp-32]
    call TiffRd16                 ; type JPEGTables
    cmp eax,7
    je .jtabtype
    cmp eax,1
    jne .jfail
.jtabtype:
    mov rcx,[rbp-504]
    add rcx,4
    mov rdx,[rbp-32]
    call TiffRd32                 ; count
    mov [rbp-520],rax
    cmp rax,4
    jb .jfail
    cmp rax,1048576
    ja .jfail                     ; tables > 1 Mio : refuse
    cmp rax,4
    ja .jtabindirect
    mov rax,[rbp-504]
    add rax,8
    mov [rbp-512],rax
    jmp .jtabchk
.jtabindirect:
    mov rcx,[rbp-504]
    add rcx,8
    mov rdx,[rbp-32]
    call TiffRd32                 ; offset tables
    mov rcx,rax
    add rcx,[rbp-520]
    cmp rcx,[rbp-16]
    ja .jfail
    add rax,[rbp-8]
    mov [rbp-512],rax
.jtabchk:
    mov rax,[rbp-512]
    cmp word [rax],0xD8FF         ; SOI
    jne .jfail
    add rax,[rbp-520]
    cmp word [rax-2],0xD9FF       ; EOI
    jne .jfail
.jnotables:
    mov rax,[rbp-8]
    add rax,[rbp-304]
    mov [rbp-560],rax             ; strip ptr / assembled ptr
    cmp qword [rbp-520],0
    jne .jassemble
    cmp word [rax],0xD8FF
    jne .jfail                    ; strip sans tables ni SOI
    mov rcx,rax
    mov rdx,[rbp-312]
    mov r8,[rbp-488]
    mov r9,[rbp-24]
    call DecodeJpegNative
    jmp .jresult
.jassemble:
    mov qword [rbp-568],0         ; octets SOI a sauter dans strip
    mov rax,[rbp-560]
    cmp word [rax],0xD8FF
    jne .jlen
    mov qword [rbp-568],2
.jlen:
    mov rax,[rbp-520]
    sub rax,2
    add rax,[rbp-312]
    sub rax,[rbp-568]
    mov [rbp-552],rax             ; assembled len
    mov rcx,[rbp-24]
    mov rax,[rbp-552]
    add rax,65536
    cmp rax,[rcx+INF_WORKSIZE]
    jbe .jworkok
    mov rax,[rbp-552]
    add rax,65536
    mov rdx,[rbp-56]
    imul rdx,[rbp-64]
    shl rdx,1
    add rax,rdx
    mov [rcx+INF_WORKNEED],rax
    mov byte [rcx+INF_DETAIL],17
    mov eax,3
    leave
    ret
.jworkok:
    mov rax,[rcx+INF_WORKPTR]
    add rax,[rcx+INF_WORKSIZE]
    sub rax,[rbp-552]
    mov [rbp-560],rax             ; assembled ptr, fin de work
    ; copie tables sans EOI
    xor r10d,r10d
    mov rcx,[rbp-520]
    sub rcx,2
.jcopy1:
    cmp r10,rcx
    jae .jcopy2init
    mov rax,[rbp-512]
    movzx eax,byte [rax+r10]
    mov rdx,[rbp-560]
    mov [rdx+r10],al
    inc r10
    jmp .jcopy1
.jcopy2init:
    mov [rbp-568],r10             ; pos dst (SOI deja comptabilise)
    xor r11d,r11d
    mov rcx,[rbp-312]
    mov rax,[rbp-8]
    add rax,[rbp-304]
    cmp word [rax],0xD8FF
    jne .jcopy2
    mov r11,2                     ; sauter SOI du strip
.jcopy2:
    cmp r11,rcx
    jae .jcall
    mov rax,[rbp-8]
    add rax,[rbp-304]
    movzx eax,byte [rax+r11]
    mov rdx,[rbp-560]
    add rdx,[rbp-568]
    mov [rdx],al
    inc qword [rbp-568]
    inc r11
    jmp .jcopy2
.jcall:
    mov rcx,[rbp-24]
    mov rax,[rcx+INF_WORKSIZE]
    mov [rbp-528],rax             ; saved workSize
    sub rax,[rbp-552]
    mov [rcx+INF_WORKSIZE],rax
    mov rcx,[rbp-560]
    mov rdx,[rbp-552]
    mov r8,[rbp-488]
    mov r9,[rbp-24]
    call DecodeJpegNative
    mov [rbp-568],rax             ; rc
    mov rcx,[rbp-24]
    mov rax,[rbp-528]
    mov [rcx+INF_WORKSIZE],rax    ; restaure meme si rc != 1
    mov rax,[rbp-568]
.jresult:
    cmp eax,3
    je .jworksmall
    cmp eax,2
    je .joutsmall
    cmp eax,1
    jne .jfail
    mov rax,[rbp-24]
    mov edx,[rax+INF_SRCW]
    cmp rdx,[rbp-56]
    jne .jfail
    mov edx,[rax+INF_SRCH]
    cmp rdx,[rbp-64]
    jne .jfail
    mov dword [rax+INF_FMT],'T'
    mov edx,[rbp-88]
    shl edx,8
    or edx,37
    mov [rax+INF_DETAIL],edx
    mov eax,1
    leave
    ret
.jworksmall:
    mov rax,[rbp-24]
    mov rcx,[rbp-552]
    add [rax+INF_WORKNEED],rcx    ; + flux assemble (0 si en place)
    mov eax,3
    leave
    ret
.joutsmall:
    mov eax,2                     ; detail 16 pose par le JPEG
    leave
    ret
.jfail:
    mov rax,[rbp-24]
    mov dword [rax+INF_DETAIL],37+(7<<8)
    xor eax,eax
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
; EPS texte %!PS (refus detail 37, contexte 2/4/5), TIFF nu (fmt 'T'). Voie appelant : 'I' (ANI/ICO) ou 'X' (EPS/TIFF)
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
    cmp qword [rbp-16],4
    jb .chktiff
    mov rcx,[rbp-8]
    cmp dword [rcx],0x53502125    ; "%!PS" EPS texte DSC
    je .epstext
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
    mov r8,[rbp-24]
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
    mov rcx,[rbp-8]
    cmp dword [rcx+16],0          ; WMF len
    jne .epswmf
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],37+(1<<8)  ; EPS DOS sans apercu
    xor eax,eax
    leave
    ret
.epswmf:
    mov rax,[rbp-32]
    mov dword [rax+INF_DETAIL],37+(3<<8)  ; apercu WMF seul, non decode
    xor eax,eax
    leave
    ret
; EPS texte DSC sans en-tete DOS : aucun apercu TIFF/WMF extractible
; (sample-1.eps cairo : PostScript vectoriel pur). Scan borne des
; marqueurs d'apercu/binaire pour un detail exact, refus propre
; rc0 : 2 aucun marqueur, 4 %%BeginPreview (EPSI hex non decode),
; 5 %%BeginBinary/%%BeginData (donnees PS, pas un conteneur image).
.epstext:
    mov rcx,[rbp-32]
    mov rdx,[rbp-16]
    shr rdx,4
    add rdx,1024
    call BudgetCharge
    test eax,eax
    jz .fail
    mov qword [rbp-136],2         ; contexte par defaut
    cmp qword [rbp-16],16
    jb .epstextdone
    mov qword [rbp-128],0         ; pos
.epstextloop:
    mov rax,[rbp-128]
    add rax,16
    cmp rax,[rbp-16]
    ja .epstextdone
    mov rcx,[rbp-8]
    add rcx,[rbp-128]
    cmp dword [rcx],0x65422525    ; "%%Be"
    jne .epstextnext
    cmp dword [rcx+4],0x506E6967  ; "ginP"
    je .epspreview
    cmp dword [rcx+4],0x426E6967  ; "ginB"
    je .epsbinary
    cmp dword [rcx+4],0x446E6967  ; "ginD"
    je .epsdata
    jmp .epstextnext
.epspreview:
    cmp dword [rcx+8],0x69766572  ; "revi"
    jne .epstextnext
    cmp word [rcx+12],0x7765      ; "ew"
    jne .epstextnext
    mov qword [rbp-136],4
    jmp .epstextdone
.epsbinary:
    cmp dword [rcx+8],0x72616E69  ; "inar"
    jne .epstextnext
    cmp byte [rcx+12],'y'
    jne .epstextnext
    mov qword [rbp-136],5
    jmp .epstextdone
.epsdata:
    cmp word [rcx+8],0x7461       ; "at"
    jne .epstextnext
    cmp byte [rcx+10],'a'
    jne .epstextnext
    mov qword [rbp-136],5
    jmp .epstextdone
.epstextnext:
    inc qword [rbp-128]
    jmp .epstextloop
.epstextdone:
    mov rax,[rbp-32]
    mov dword [rax+INF_FMT],'X'
    mov edx,[rbp-136]
    shl edx,8
    or edx,37
    mov [rax+INF_DETAIL],edx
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
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call TiffDecode
    test eax,eax
    jnz .tiffret
    mov rcx,[rbp-32]
    cmp byte [rcx+INF_DETAIL],33      ; never retry a budget expiry
    je .tiffret
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    call DngPreviewIfd76
    test rax,rax
    jz .tiffret
    mov r10,rax
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call TiffDecodeAt76
.tiffret:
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

%include "dng_preview_v76.inc"

%include "fax_decode_v77.inc"
%include "fax_sff_v77.inc"

%include "tiff_layout78.inc"
