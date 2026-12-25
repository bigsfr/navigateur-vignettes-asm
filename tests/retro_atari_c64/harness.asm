; Harnais Linux retro_atari_c64.inc : memes sources que main.asm
; (Windows). Decodeurs purs, convention Win64 (rcx,rdx,r8,r9[,ext])
; conservee.
;
; Mode executable (defaut) :
;   nasm -f elf64 -i . tests/retro_atari_c64/harness.asm -o /tmp/hr.o
;   ld /tmp/hr.o -o /tmp/harness_retro
;   harness_retro <mode> <fichier> <sortie> <thumbSize> [ext]
;   mode numerique : 0 dispatch contenu (DecodeRetroAtariC64Native),
;     1 par extension (DecodeRetroExtNative, ext = argv[5]),
;     2 pi1, 3 pi2, 4 pi3, 5 pc1, 6 pc2, 7 pc3, 8 neo, 9 spc,
;     10 sps, 11 spu, 12 koala, 13 doodle, 14 artstudio, 15 fli,
;     16 macpaint, 17 gemimg, 18 degas.
;   Sortie : en-tete 80 o, 10 qwords (rc, srcW, srcH, outW, outH,
;   detail, fmt, workNeeded, scale, budget restant), puis pixels BGRA
;   outW*outH*4 si rc=1. Buffers fixes : entree 64 Mio, sortie
;   256 Mio, work 256 Mio.
;
; Mode bibliotheque (harnais guard C, pages PROT_NONE apres
; fichier/pixels/work, sentinelles registres callee-saved) :
;   nasm -f elf64 -DGUARD_LIB -i . tests/retro_atari_c64/harness.asm -o /tmp/hr.o
;   gcc tests/retro_atari_c64/guard.c /tmp/hr.o -o /tmp/guard_retro
;   guard_retro <mode> <fichier> [outCap] [workCap] [budget] [ext]
BITS 64
default rel
%ifdef GUARD_LIB
section .text
global DecodeRetroAtariC64Native
global DecodeRetroExtNative
global DecodeRetroPi1Native
global DecodeRetroPi2Native
global DecodeRetroPi3Native
global DecodeRetroPc1Native
global DecodeRetroPc2Native
global DecodeRetroPc3Native
global DecodeRetroNeoNative
global DecodeRetroSpcNative
global DecodeRetroSpsNative
global DecodeRetroSpuNative
global DecodeRetroKoalaNative
global DecodeRetroDoodleNative
global DecodeRetroArtStudioNative
global DecodeRetroFliNative
global DecodeRetroMacPaintNative
global DecodeRetroGemImgNative
global DecodeRetroDegasNative
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "retro_atari_c64.inc"
%else
section .bss
alignb 64
inbuf resb 67108864
outbuf resb 268435456
workbuf resb 268435456
info resb 128
hdr resb 80
section .data
align 8
functab:
    dq DecodeRetroAtariC64Native
    dq DecodeRetroExtNative
    dq DecodeRetroPi1Native
    dq DecodeRetroPi2Native
    dq DecodeRetroPi3Native
    dq DecodeRetroPc1Native
    dq DecodeRetroPc2Native
    dq DecodeRetroPc3Native
    dq DecodeRetroNeoNative
    dq DecodeRetroSpcNative
    dq DecodeRetroSpsNative
    dq DecodeRetroSpuNative
    dq DecodeRetroKoalaNative
    dq DecodeRetroDoodleNative
    dq DecodeRetroArtStudioNative
    dq DecodeRetroFliNative
    dq DecodeRetroMacPaintNative
    dq DecodeRetroGemImgNative
    dq DecodeRetroDegasNative
section .text
global _start
%include "decoders.inc"
%include "jpeg-perf-v42.inc"
%include "jpeg-perf-v43.inc"
%include "retro_atari_c64.inc"
_start:
    mov rax,[rsp]
    cmp rax,5
    jb .fail
    mov r12,[rsp+16]              ; mode texte
    mov r13,[rsp+24]              ; fichier
    mov r14,[rsp+32]              ; sortie
    mov r15,[rsp+40]              ; thumbSize texte
    ; atoi mode -> hdr+64, atoi thumb -> hdr+72
    xor eax,eax
    mov rcx,r12
.atoi1:
    movzx edx,byte [rcx]
    test edx,edx
    jz .atoi1done
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .atoi1
.atoi1done:
    mov [hdr+64],rax
    xor eax,eax
    mov rcx,r15
.atoi2:
    movzx edx,byte [rcx]
    test edx,edx
    jz .atoi2done
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .atoi2
.atoi2done:
    mov [hdr+72],rax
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
    mov rax,[hdr+64]
    cmp rax,18
    ja .fail
    lea rcx,[functab]
    mov rax,[rcx+rax*8]
    ; 5e argument (ext) dans l'ombre Win64 : [rsp+32] avant call
    sub rsp,40
    mov rcx,[rsp+40+48]           ; argv[5] si present (argc>=6)
    mov [rsp+32],rcx
    lea rcx,[inbuf]
    mov rdx,rbp
    mov r8,[hdr+72]
    lea r9,[info]
    call rax
    add rsp,40
    mov [hdr],rax                 ; rc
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
    mov esi,0x241                 ; O_WRONLY|O_CREAT|O_TRUNC
    mov edx,0x1A4                 ; 0644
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
    lea rdx,[rax*4]
    mov rax,1
    mov rdi,rbx
    lea rsi,[outbuf]
    syscall
.close:
    mov rax,3
    mov rdi,rbx
    syscall
    mov rax,60
    xor edi,edi
    syscall
.fail:
    mov rax,60
    mov edi,2
    syscall
%endif
