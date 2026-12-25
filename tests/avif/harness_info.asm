; Harnais Linux v50 : dump info AvifParse (4096 o) pour verifier les
; champs loop filter stockes par avif.inc contre ref_avif.py.
; Usage : harness_info fichier.avif sortie.bin
; Sortie : u32 code parse, puis info[4096].
bits 64
global _start
default rel
%include "../../avif.inc"

section .bss
filebuf: resb 16777216
info:    resb 4096
hdr:     resb 4

section .text
_start:
    mov rax,[rsp]
    cmp rax,3
    jb .exit2
    mov rdi,[rsp+16]
    xor esi,esi
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    xor r13d,r13d
.readloop:
    lea rsi,[filebuf]
    add rsi,r13
    mov edx,16777216
    sub rdx,r13
    jz .readdone
    mov rdi,r12
    xor eax,eax
    syscall
    test rax,rax
    jle .readdone
    add r13,rax
    jmp .readloop
.readdone:
    mov rdi,r12
    mov eax,3
    syscall
    lea rcx,[filebuf]
    mov rdx,r13
    lea r8,[info]
    sub rsp,40
    call AvifParse
    add rsp,40
    mov [hdr],eax
    mov rdi,[rsp+24]
    mov esi,0x241
    mov edx,0x1A4
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    mov rdi,r12
    lea rsi,[hdr]
    mov edx,4
    call .writeall
    mov rdi,r12
    lea rsi,[info]
    mov edx,4096
    call .writeall
    mov rdi,r12
    mov eax,3
    syscall
    xor edi,edi
    mov eax,60
    syscall
.exit2:
    mov edi,2
    mov eax,60
    syscall
.writeall:
    test rdx,rdx
    jz .wadone
    push rbx
    mov rbx,rdx
    mov eax,1
    syscall
    pop rbx
    test rax,rax
    jle .wadone
    add rsi,rax
    sub rbx,rax
    mov rdx,rbx
    jmp .writeall
.wadone:
    ret
