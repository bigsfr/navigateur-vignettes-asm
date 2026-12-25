; Harnais Linux SAI2/GRP (sai2grp.inc) : memes sources que main.asm
; (Windows). Decodeurs purs, convention Win64 (rcx,rdx,r8,r9) conservee.
;
; Mode executable (defaut) :
;   nasm -f elf64 -i . tests/harness_sai2grp.asm -o /tmp/hp.o
;   ld /tmp/hp.o -o /tmp/harness_sai2grp
;   harness_sai2grp <c|d>[o|w] <fichier> <sortie> <thumbSize>
;   c = DecodeSai2Native, d = DecodeGrpNative,
;   suffixe o = outCap=16, w = workSize=1024.
;   Sortie : en-tete 80 o, 10 qwords (rc, srcW, srcH, outW, outH,
;   detail, fmt, workNeeded, scale, budget restant), puis pixels BGRA
;   outW*outH*4 si rc=1. Buffers fixes : entree 64 Mio (lecture bornee,
;   un fichier plus grand est tronque pour le decodeur), sortie
;   256 Mio, work 256 Mio.
;
; Mode bibliotheque (harnais guard C genere par test_sai2grp.py,
; pages PROT_NONE apres fichier/pixels/work) :
;   nasm -f elf64 -DGUARD_LIB -i . tests/harness_sai2grp.asm -o /tmp/hp.o
;   gcc guard.c /tmp/hp.o -o /tmp/guard_sai2grp
BITS 64
default rel
%ifdef GUARD_LIB
section .text
global DecodeSai2Native
global DecodeGrpNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "bmpfix.inc"
%include "sai2grp.inc"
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
%include "bmpfix.inc"
%include "sai2grp.inc"
_start:
    mov rax,[rsp]
    cmp rax,5
    jb .fail
    mov r12,[rsp+16]              ; mode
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
    mov [hdr+72],rax              ; thumb temporaire
    mov rax,2                     ; open
    mov rdi,r13
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    xor ebp,ebp                   ; octets lus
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
    lea rax,[info]
    lea rcx,[outbuf]
    mov [rax+16],rcx
    lea rcx,[workbuf]
    mov [rax+24],rcx
    mov qword [rax+32],268435456
    mov qword [rax+48],268435456
    movzx eax,byte [r12+1]
    cmp eax,'o'
    jne .noto
    lea rax,[info]
    mov qword [rax+48],16         ; outCap minuscule
.noto:
    cmp eax,'w'
    jne .notw
    lea rax,[info]
    mov qword [rax+32],1024       ; workSize minuscule
.notw:
    movzx eax,byte [r12]
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+72]
    lea r9,[info]
    cmp eax,'c'
    je .sai2
    cmp eax,'d'
    je .grp
    jmp .fail
.sai2:
    call DecodeSai2Native
    jmp .result
.grp:
    call DecodeGrpNative
.result:
    mov [hdr],rax                 ; rc
    lea rax,[info]
    mov eax,[rax]
    mov [hdr+8],rax               ; srcW
    lea rax,[info]
    mov eax,[rax+4]
    mov [hdr+16],rax              ; srcH
    lea rax,[info]
    mov eax,[rax+8]
    mov [hdr+24],rax              ; outW
    lea rax,[info]
    mov eax,[rax+12]
    mov [hdr+32],rax              ; outH
    lea rax,[info]
    mov eax,[rax+64]
    mov [hdr+40],rax              ; detail
    lea rax,[info]
    mov eax,[rax+44]
    mov [hdr+48],rax              ; fmt
    lea rax,[info]
    mov rax,[rax+56]
    mov [hdr+56],rax              ; workNeeded
    lea rax,[info]
    mov eax,[rax+40]
    mov [hdr+64],rax              ; scale
    lea rax,[info]
    mov rax,[rax+72]
    mov [hdr+72],rax              ; budget restant
    mov rax,2                     ; open sortie
    mov rdi,r14
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov rbx,rax
    mov rax,1                     ; write en-tete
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
    mov rax,1                     ; write pixels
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
