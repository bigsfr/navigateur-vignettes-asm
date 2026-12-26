; Harnais de test Linux du decodeur BMP (bmpfix.inc, ABI decoders.inc).
; Usage : harness_bmpfix <fichier.bmp> <sortie> <thumbSize>
; Sortie : en-tete 64 o (resultat, srcW, srcH, outW, thumb, outH, detail,
; workNeeded) puis pixels BGRA outW*outH*4 si resultat=1.
; Avec -DGUARD_EXPORT : exporte seulement DecodeBmpRleNative (lien avec
; harness_guard_bmpfix.c, pages PROT_NONE).
BITS 64
default rel
%ifdef GUARD_EXPORT
section .text
global DecodeBmpRleNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG
%include "jpeg-perf-v43.inc"
%include "bmpfix.inc"
%else
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 268435456
workbuf resb 1048576
info resb 128
hdr resb 64
section .text
global _start
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG
%include "jpeg-perf-v43.inc"
%include "bmpfix.inc"
_start:
    mov rax,[rsp]
    cmp rax,4
    jb .fail
    mov r12,[rsp+16]              ; fichier
    mov r13,[rsp+24]              ; sortie
    mov r14,[rsp+32]              ; thumbSize texte
    xor eax,eax
    mov rcx,r14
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
    mov rax,2                     ; open
    mov rdi,r12
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp
.readloop:
    mov rax,0                     ; read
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
    mov rax,3                     ; close
    mov rdi,rbx
    syscall
    lea rax,[info]
    lea rcx,[outbuf]
    mov [rax+16],rcx
    lea rcx,[workbuf]
    mov [rax+24],rcx
    mov qword [rax+32],1048576
    mov qword [rax+48],268435456
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+32]
    lea r9,[info]
    call DecodeBmpRleNative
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
    mov eax,[rax+64]
    mov [hdr+48],rax
    lea rax,[info]
    mov rax,[rax+56]
    mov [hdr+56],rax
    mov rax,2                     ; open sortie
    mov rdi,r13
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1                     ; write en-tete
    mov rdi,rbx
    lea rsi,[hdr]
    mov rdx,64
    syscall
    cmp qword [hdr],1
    jne .close
    mov rax,[hdr+24]
    imul rax,[hdr+40]
    shl rax,2
    mov rdx,rax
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
%endif
