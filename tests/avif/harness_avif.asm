; Harnais de test Linux du parseur AVIF phase 1 (avif.inc).
; Usage : harness_avif <entree.avif> <sortie.bin>
; Sortie : en-tete 16 o (status q, is_avif q), structure info 8192 o (dump tronque 4096, compat tests v26),
; puis octets de l'item primaire (si bornes valides), puis octets de
; l'item alpha (si bornes valides). Code retour 0 si E/S ok (le statut
; du parseur est dans le fichier), 1 si erreur E/S. Un crash (signal)
; sur fichier corrompu = echec de test.
BITS 64
default rel
section .bss
alignb 64
inbuf resb 67108864
info resb 8192
hdr resb 16
section .text
global _start
%include "../../avif.inc"
_start:
    mov rax,[rsp]
    cmp rax,3
    jb .fail
    mov r12,[rsp+16]            ; entree
    mov r13,[rsp+24]            ; sortie
    mov rax,2                   ; open
    mov rdi,r12
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp                 ; total lu
.readloop:
    cmp rbp,67108864
    jae .readdone
    mov rax,0                   ; read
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
    lea rcx,[inbuf]
    mov rdx,rbp
    call AvifIsAvif
    mov [hdr+8],rax
    lea rcx,[inbuf]
    mov rdx,rbp
    lea r8,[info]
    call AvifParse
    mov [hdr],rax
    mov rax,2
    mov rdi,r13
    mov esi,0x241               ; O_WRONLY|O_CREAT|O_TRUNC
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1
    mov rdi,rbx
    lea rsi,[hdr]
    mov rdx,16
    syscall
    mov rax,1
    mov rdi,rbx
    lea rsi,[info]
    mov rdx,4096
    syscall
    ; item primaire si bornes valides dans le fichier lu
    lea rax,[info]
    mov rcx,[rax+48]            ; item_off
    mov rdx,[rax+56]            ; item_len
    test rdx,rdx
    jz .alpha
    lea rax,[rcx+rdx]
    cmp rax,rbp
    ja .alpha
    mov rax,1
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rcx
    syscall
.alpha:
    lea rax,[info]
    mov rcx,[rax+400]           ; alpha_off
    mov rdx,[rax+408]           ; alpha_len
    test rdx,rdx
    jz .close
    lea rax,[rcx+rdx]
    cmp rax,rbp
    ja .close
    mov rax,1
    mov rdi,rbx
    lea rsi,[inbuf]
    add rsi,rcx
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
