; Harnais de test Linux des decodeurs purs (decoders.inc).
; Usage : harness <g|p|j|e> <fichier> <sortie> <thumbSize>
; Sortie : en-tete 64 o (resultat, srcW, srcH, outW, thumb, outH, scale,
; workNeeded) puis pixels BGRA outW*outH*4 si resultat=1.
BITS 64
default rel
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 134217728
workbuf resb 268435456
info resb 128
hdr resb 64
section .text
global _start
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG
%include "jpeg-perf-v43.inc"
%include "pcxpsd.inc"
%include "exr_scanline_v76.inc"
%include "anieps.inc"
_start:
    mov rax,[rsp]
    cmp rax,5
    jb .fail
    mov r12,[rsp+16]
    mov r13,[rsp+24]
    mov r14,[rsp+32]
    mov r15,[rsp+40]
    xor eax,eax
    mov rcx,r15
.atoi:
    movzx edx,byte [rcx]
    test edx,edx
    jz .atoidone
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .atoi
.atoidone:
    mov [hdr+32],rax
    mov rax,2
    mov rdi,r13
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp
.readloop:
    mov rax,0
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rbp
    mov rdx,1048576
    syscall
    test rax,rax
    jle .readdone
    add rbp,rax
    jmp .readloop
.readdone:
    mov rax,3
    mov rdi,rbx
    syscall
    lea rax,[info]
    lea rcx,[outbuf]
    mov [rax+16],rcx
    lea rcx,[workbuf]
    mov [rax+24],rcx
    mov qword [rax+32],268435456
    mov qword [rax+48],134217728
    movzx eax,byte [r12]
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+32]
    lea r9,[info]
    cmp eax,'s'
    je .sff77
    cmp eax,'x'
    je .exr76
    cmp eax,'g'
    je .gif
    cmp eax,'p'
    je .png
    cmp eax,'j'
    je .jpg
    cmp eax,'e'
    je .exif
    cmp eax,'a'
    je .anieps
    cmp eax,'r'
    je .iafrle
    jmp .fail
.sff77:
    call DecodeSff77
    jmp .result
.exr76:
    call DecodeExrScan76
    jmp .result
.gif:
    call DecodeGifNative
    jmp .result
.png:
    call DecodePngNative
    jmp .result
.jpg:
    call DecodeJpegNative
    jmp .result
.exif:
    lea r8,[info]
    call ExifFindThumb
    jmp .result
.anieps:
    call DecodeAniEpsNative
    jmp .result
.iafrle:
    ; rdx=len fichier IAF complet : en-tete 12 o, sortie outbuf,
    ; taille = dword+8 & 0x7FFFFFFF ; resultat 1/0, srcW=taille
    cmp rdx,12
    jb .iaffail
    lea rcx,[inbuf]
    mov eax,[rcx+8]
    and eax,0x7FFFFFFF
    lea rcx,[info]
    mov [rcx],eax
    mov [rcx+8],eax
    mov dword [rcx+12],1
    lea rcx,[inbuf]
    mov r9d,[rcx+8]
    and r9d,0x7FFFFFFF
    lea rcx,[inbuf+12]
    sub rdx,12
    lea r8,[outbuf]
    call IafRleExpand
    jmp .result
.iaffail:
    xor eax,eax
.result:
    mov [hdr],rax
    lea rax,[info]
    mov eax,[rax]
    mov [hdr+8],rax
    lea rax,[info]
    mov eax,[rax+4]
    mov [hdr+16],rax
    lea rax,[info]
    mov eax,[rax+8]
    mov [hdr+24],rax
    lea rax,[info]
    mov eax,[rax+12]
    mov [hdr+40],rax
    lea rax,[info]
    mov eax,[rax+40]
    mov [hdr+48],rax
    lea rax,[info]
    mov rax,[rax+56]
    mov [hdr+56],rax
    mov rax,2
    mov rdi,r14
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1
    mov rdi,rbx
    lea rsi,[hdr]
    mov rdx,64
    syscall
    cmp qword [hdr],1
    jne .close
    movzx eax,byte [r12]
    cmp eax,'e'
    je .close
    cmp eax,'r'
    jne .pixsz
    mov rdx,[hdr+24]              ; mode r : octets bruts decompresses
    jmp .pixwr
.pixsz:
    mov rax,[hdr+24]
    imul rax,[hdr+40]
    shl rax,2
    mov rdx,rax
.pixwr:
    mov rax,1
    mov rdi,rbx
    lea rsi,[outbuf]
    syscall
.close:
    mov rax,3
    mov rdi,rbx
    syscall
    xor edi,edi
    mov rax,60
    syscall
.fail:
    mov edi,1
    mov rax,60
    syscall
