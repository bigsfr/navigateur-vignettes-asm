; Harnais Linux PSP : memes sources que main.asm (Windows).
; Decodeur pur, convention Win64 (rcx,rdx,r8,r9) conservee.
; Usage : harness_psp <fichier.psp> <sortie> <thumbSize> [outCap] [workSize] [budget]
; Sortie : en-tete 96 o de qwords (rc, srcW, srcH, outW, outH, scale, fmt,
; detail, workNeeded, diag0, diag1, budgetRestant) puis pixels BGRA
; outW*outH*4 si rc=1. outCap/workSize/budget 0 ou absents = defauts
; (buffers reels ci-dessous, budget defaut du decodeur).
; Assemble avec -DPSP_GUARD : pas de _start, seul DecodePspNative est
; exporte pour le harnais guard C genere par tests/test_psp_v41.py.
BITS 64
default rel
%ifndef PSP_GUARD
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 134217728
workbuf resb 268435456
info resb 128
hdr resb 96
%endif
section .text
global DecodePspNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG
%include "jpeg-perf-v43.inc"
%include "psp.inc"
%ifndef PSP_GUARD
global _start
_start:
    mov rax,[rsp]
    cmp rax,4
    jb .fail
    mov r12,[rsp+16]              ; fichier
    mov r13,[rsp+24]              ; sortie
    mov r14,[rsp+32]              ; thumb
    ; atoi thumb -> hdr+40 (temporaire)
    mov rcx,r14
    call .atoi
    mov [hdr+40],rax
    ; defauts info
    lea rax,[info]
    lea rcx,[outbuf]
    mov [rax+16],rcx
    lea rcx,[workbuf]
    mov [rax+24],rcx
    mov qword [rax+32],268435456
    mov qword [rax+48],134217728
    ; arguments optionnels outCap/workSize/budget
    mov rax,[rsp]
    cmp rax,5
    jb .read
    mov rcx,[rsp+40]
    call .atoi
    test rax,rax
    jz .argwork
    lea rcx,[info]
    mov [rcx+48],rax
.argwork:
    mov rax,[rsp]
    cmp rax,6
    jb .read
    mov rcx,[rsp+48]
    call .atoi
    test rax,rax
    jz .argbudget
    lea rcx,[info]
    mov [rcx+32],rax
.argbudget:
    mov rax,[rsp]
    cmp rax,7
    jb .read
    mov rcx,[rsp+56]
    call .atoi
    test rax,rax
    jz .read
    lea rcx,[info]
    mov [rcx+72],rax              ; budget unites (deadline 0 = pas de rdtsc)
    mov qword [rcx+80],0
.read:
    mov rax,2                     ; open
    mov rdi,r12
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp                   ; longueur lue
.readloop:
    cmp rbp,67108864
    jae .readdone
    mov rax,0                     ; read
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
    mov rax,3                     ; close
    mov rdi,rbx
    syscall
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+40]
    lea r9,[info]
    call DecodePspNative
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
    mov eax,[rax+40]
    mov [hdr+40],rax
    lea rax,[info]
    mov eax,[rax+44]
    mov [hdr+48],rax
    lea rax,[info]
    mov eax,[rax+64]
    mov [hdr+56],rax
    lea rax,[info]
    mov rax,[rax+56]
    mov [hdr+64],rax
    lea rax,[info]
    mov rax,[rax+88]
    mov [hdr+72],rax
    lea rax,[info]
    mov rax,[rax+96]
    mov [hdr+80],rax
    lea rax,[info]
    mov rax,[rax+72]
    mov [hdr+88],rax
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
    mov rdx,96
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
.atoi:
    xor eax,eax
.atoiloop:
    movzx edx,byte [rcx]
    test edx,edx
    jz .atoidone
    cmp edx,'0'
    jb .atoidone
    cmp edx,'9'
    ja .atoidone
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .atoiloop
.atoidone:
    ret
.fail:
    mov edi,1
    mov rax,60
    syscall
%endif
