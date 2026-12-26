; Harnais Linux retro_misc (retro_misc.inc) : memes sources que
; main.asm (Windows). Decodeurs purs, convention Win64 (rcx,rdx,r8,r9)
; conservee.
;
; Mode executable (defaut) :
;   nasm -f elf64 -i . tests/retro_misc/harness_retro_misc.asm -o /tmp/hrm.o
;   ld /tmp/hrm.o -o /tmp/harness_retro_misc
;   harness_retro_misc <mode> <fichier> <sortie> <thumbSize>
;   mode : 1 SC2, 2 SC5, 3 SC7, 4 SC8, 5 GE5, 6 CPC, 7 HGR, 8 SHR,
;          9 MAG, a NES CHR, b Game Boy, c Falcon XGA, d ZX ecran.
;   Sortie : en-tete 80 o, 10 qwords (rc, srcW, srcH, outW, outH,
;   detail, fmt, workNeeded, scale, budget restant), puis pixels BGRA
;   outW*outH*4 si rc=1. Buffers fixes : entree 64 Mio (lecture
;   bornee, un fichier plus grand est tronque pour le decodeur),
;   sortie 256 Mio, work 64 Mio.
;
; Mode bibliotheque (harnais guard C genere par test_retro_misc.py,
; pages PROT_NONE apres fichier/pixels/work) :
;   nasm -f elf64 -DGUARD_LIB -i . \
;     tests/retro_misc/harness_retro_misc.asm -o /tmp/hrm.o
;   gcc guard.c /tmp/hrm.o -o /tmp/guard_retro_misc
BITS 64
default rel
%ifdef GUARD_LIB
section .text
global DecodeRetroMsxSc2Native
global DecodeRetroMsxSc5Native
global DecodeRetroMsxSc7Native
global DecodeRetroMsxSc8Native
global DecodeRetroMsxGe5Native
global DecodeRetroCpcNative
global DecodeAppleApf
global DecodeAppleDhr77
global DecodeRetroAppleHgrNative
global DecodeRetroAppleShrNative
global DecodePc98Arv78
global DecodePc88Kitty78
global DecodePc98Ebd78
global DecodePc98Nl378
global DecodeRetroMagNative
global DecodeRetroNesChrNative
global DecodeRetroGbTilesNative
global DecodeRetroFalconXgaNative
global DecodeSymbosGraphic
global DecodeRetroZxScreenNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; dependance decoders.inc
%include "jpeg-perf-v43.inc"
%include "retro_misc.inc"
%else
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 268435456
workbuf resb 67108864
info resb 128
hdr resb 80
section .text
global _start
%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; dependance decoders.inc
%include "jpeg-perf-v43.inc"
%include "retro_misc.inc"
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
    mov qword [rax+32],67108864
    mov qword [rax+48],268435456
    movzx eax,byte [r12]
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+72]
    lea r9,[info]
    cmp eax,'1'
    je .m1
    cmp eax,'2'
    je .m2
    cmp eax,'3'
    je .m3
    cmp eax,'4'
    je .m4
    cmp eax,'5'
    je .m5
    cmp eax,'6'
    je .m6
    cmp eax,'7'
    je .m7
    cmp eax,'f'
    je .mf
    cmp eax,'e'
    je .me
    cmp eax,'k'
    je .map83
    cmp eax,'q'
    je .m6sc
    cmp eax,'8'
    je .m8
    cmp eax,'i'
    je .marv
    cmp eax,'h'
    je .mkty
    cmp eax,'j'
    je .mebd
    cmp eax,'g'
    je .mnl
    cmp eax,'9'
    je .m9
    cmp eax,'a'
    je .ma
    cmp eax,'b'
    je .mb
    cmp eax,'c'
    je .mc
    cmp eax,'s'
    je .msgx
    cmp eax,'d'
    je .md
    jmp .fail
.map83:
    call DecodeKaguyaAp83
    jmp .result
.m6sc:
    call DecodeRetroMsxSc6Native
    jmp .result
.m1:
    call DecodeRetroMsxSc2Native
    jmp .result
.m2:
    call DecodeRetroMsxSc5Native
    jmp .result
.m3:
    call DecodeRetroMsxSc7Native
    jmp .result
.m4:
    call DecodeRetroMsxSc8Native
    jmp .result
.m5:
    call DecodeRetroMsxGe5Native
    jmp .result
.m6:
    call DecodeRetroCpcNative
    jmp .result
.m7:
    call DecodeRetroAppleHgrNative
    jmp .result
.mf:
    call DecodeAppleApf
    jmp .result
.me:
    call DecodeAppleDhr77
    jmp .result
.m8:
    call DecodeRetroAppleShrNative
    jmp .result
.marv:
    call DecodePc98Arv78
    jmp .result
.mkty:
    call DecodePc88Kitty78
    jmp .result
.mebd:
    call DecodePc98Ebd78
    jmp .result
.mnl:
    call DecodePc98Nl378
    jmp .result
.m9:
    call DecodeRetroMagNative
    jmp .result
.ma:
    call DecodeRetroNesChrNative
    jmp .result
.mb:
    call DecodeRetroGbTilesNative
    jmp .result
.mc:
    call DecodeRetroFalconXgaNative
    jmp .result
.msgx:
    call DecodeSymbosGraphic
    jmp .result
.md:
    call DecodeRetroZxScreenNative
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
