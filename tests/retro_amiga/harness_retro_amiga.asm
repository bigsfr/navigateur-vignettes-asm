; Harnais Linux retro_amiga (retro_amiga.inc) : memes sources que
; main.asm (Windows). Decodeur pur, convention Win64 (rcx,rdx,r8,r9).
;
; Mode executable (defaut) :
;   nasm -f elf64 -i . tests/retro_amiga/harness_retro_amiga.asm -o /tmp/hra.o
;   ld /tmp/hra.o -o /tmp/harness_retro_amiga
;   harness_retro_amiga <a> <fichier> <sortie> <thumbSize>
;   Sortie : en-tete 80 o, 10 qwords (rc, srcW, srcH, outW, outH,
;   detail, fmt, workNeeded, scale, budget restant), puis pixels BGRA
;   outW*outH*4 si rc=1. Buffers fixes : entree 64 Mio, sortie
;   256 Mio, work 256 Mio.
;
; Mode bibliotheque (guard C tests/retro_amiga/guard_retro_amiga.c,
; pages PROT_NONE apres fichier/pixels/work) :
;   nasm -f elf64 -DGUARD_LIB -i . tests/retro_amiga/harness_retro_amiga.asm -o /tmp/hra.o
;   gcc tests/retro_amiga/guard_retro_amiga.c /tmp/hra.o -o /tmp/guard_retro_amiga
BITS 64
default rel
%ifdef GUARD_LIB
section .text
global DecodeRetroAmigaNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "psp.inc" ; strict raw DEFLATE shared with native decoders
%include "retro_amiga.inc"
%else
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 268435456
workbuf resb 268435456
info resb 128
hdr resb 80
section .text
global _start
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "psp.inc" ; strict raw DEFLATE shared with native decoders
%include "retro_amiga.inc"
_start:
    mov rax,[rsp]
    cmp rax,5
    jb .fail
    mov r13,[rsp+24]              ; fichier
    mov r14,[rsp+32]              ; sortie
    mov r15,[rsp+40]              ; thumbSize texte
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
    mov [hdr+72],rax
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
    cmp rbp,67108864
    jae .readdone
    mov rax,0
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rbp
    mov rdx,1048576
    mov rcx,67108864
    sub rcx,rbp
    cmp rdx,rcx
    jbe .readgo
    mov rdx,rcx
.readgo:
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
    mov qword [rax+48],268435456
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+72]
    lea r9,[info]
    call DecodeRetroAmigaNative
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
    mov [hdr+32],rax
    lea rax,[info]
    mov eax,[rax+64]
    mov [hdr+40],rax
    lea rax,[info]
    mov eax,[rax+44]
    mov [hdr+48],rax
    lea rax,[info]
    mov rax,[rax+56]
    mov [hdr+56],rax
    lea rax,[info]
    mov eax,[rax+40]
    mov [hdr+64],rax
    lea rax,[info]
    mov rax,[rax+72]
    mov [hdr+72],rax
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
    mov rdx,80
    syscall
    cmp qword [hdr],1
    jne .close
    mov rax,[hdr+24]
    imul rax,[hdr+32]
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
