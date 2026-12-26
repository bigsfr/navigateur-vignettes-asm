; Harnais de test Linux du decodeur SVG (meme svg.inc que Windows).
; Usage : harness <fichier.svg> <sortie> <thumb> [outCap] [workSize] [repeat]
; outCap/workSize 0 ou absents = capacites pleines du harnais.
; Sortie : en-tete 128 o qwords (rc, srcW, srcH, outW, thumb, outH,
; scale, workNeeded, detail, format, regsOk) puis BGRA si rc=1.
; regsOk=1 si rbx,rbp,rdi,rsi,r12-r15 preserves (sentinelles).
BITS 64
default rel
section .bss
alignb 64
inbuf resb 17825792
outbuf resb 4194304
workbuf resb 100663296
info resb 128
hdr resb 128
args resq 8
section .text
global _start
%include "../../decoders.inc"
%include "../../jpeg-perf-v42.inc"
%include "../../jpeg-perf-v43.inc"
%include "../../svg.inc"
_start:
    mov rax,[rsp]
    cmp rax,4
    jb .fail
    mov rax,[rsp+16]
    mov [args],rax             ; fichier
    mov rax,[rsp+24]
    mov [args+8],rax           ; sortie
    mov rcx,[rsp+32]
    call atoi
    mov [hdr+32],rax           ; thumb
    mov qword [args+16],4194304
    mov qword [args+24],100663296
    mov qword [args+32],1
    cmp qword [rsp],5
    jb .capsdone
    mov rcx,[rsp+40]
    call atoi
    test rax,rax
    jz .cap2
    mov [args+16],rax
.cap2:
    cmp qword [rsp],6
    jb .capsdone
    mov rcx,[rsp+48]
    call atoi
    test rax,rax
    jz .cap3
    mov [args+24],rax
.cap3:
    cmp qword [rsp],7
    jb .capsdone
    mov rcx,[rsp+56]
    call atoi
    test rax,rax
    jz .capsdone
    mov [args+32],rax
.capsdone:
    mov rax,2
    mov rdi,[args]
    xor esi,esi
    xor edx,edx
    syscall
    test rax,rax
    js .fail
    mov [args+40],rax          ; fd
    xor ebp,ebp                ; lu
.readloop:
    mov rax,0
    mov rdi,[args+40]
    lea rsi,[inbuf]
    add rsi,rbp
    mov rdx,1048576
    syscall
    test rax,rax
    jle .readdone
    add rbp,rax
    cmp rbp,17825792
    jb .readloop
.readdone:
    mov [args+48],rbp
    mov rax,3
    mov rdi,[args+40]
    syscall
    mov qword [hdr+80],1       ; regsOk par defaut
.callloop:
    lea rax,[info]
    lea rcx,[outbuf]
    mov [rax+16],rcx
    lea rcx,[workbuf]
    mov [rax+24],rcx
    mov rcx,[args+24]
    mov [rax+32],rcx
    mov rcx,[args+16]
    mov [rax+48],rcx
    mov qword [rax+72],0       ; v32 budget par appel (repeat = fichiers)
    mov qword [rax+80],0
    ; sentinelles registres preserves
    mov rbx,0x1122334455667788
    mov rbp,0x2233445566778899
    mov rdi,0x33445566778899AA
    mov rsi,0x445566778899AABB
    mov r12,0x5566778899AABBCC
    mov r13,0x66778899AABBCCDD
    mov r14,0x778899AABBCCDDEE
    mov r15,0x8899AABBCCDDEEFF
    lea rcx,[inbuf]
    mov rdx,[args+48]
    mov r8,[hdr+32]
    lea r9,[info]
    ; rsp doit etre %16==0 avant call : _start rsp%16=0, aucun push
    call DecodeSvgNative
    mov [hdr],rax
    mov rax,0x1122334455667788
    cmp rbx,rax
    jne .regsbad
    mov rax,0x2233445566778899
    cmp rbp,rax
    jne .regsbad
    mov rax,0x33445566778899AA
    cmp rdi,rax
    jne .regsbad
    mov rax,0x445566778899AABB
    cmp rsi,rax
    jne .regsbad
    mov rax,0x5566778899AABBCC
    cmp r12,rax
    jne .regsbad
    mov rax,0x66778899AABBCCDD
    cmp r13,rax
    jne .regsbad
    mov rax,0x778899AABBCCDDEE
    cmp r14,rax
    jne .regsbad
    mov rax,0x8899AABBCCDDEEFF
    cmp r15,rax
    jne .regsbad
    jmp .regsok
.regsbad:
    mov qword [hdr+80],0
.regsok:
    dec qword [args+32]
    jnz .callloop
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
    lea rax,[info]
    mov eax,[rax+64]
    mov [hdr+64],rax
    lea rax,[info]
    mov eax,[rax+44]
    mov [hdr+72],rax
    lea rax,[info]
    mov eax,[rax+88]
    mov [hdr+88],rax           ; V84 reason subsidiary code
    mov rax,2
    mov rdi,[args+8]
    mov esi,0x241
    mov edx,0x1A4
    syscall
    test rax,rax
    js .fail
    mov [args+40],rax
    mov rax,1
    mov rdi,[args+40]
    lea rsi,[hdr]
    mov rdx,128
    syscall
    cmp qword [hdr],1
    jne .close
    mov rax,[hdr+24]
    imul rax,[hdr+40]
    shl rax,2
    mov rdx,rax
    mov rax,1
    mov rdi,[args+40]
    lea rsi,[outbuf]
    syscall
.close:
    mov rax,3
    mov rdi,[args+40]
    syscall
    xor edi,edi
    mov rax,60
    syscall
.fail:
    mov edi,1
    mov rax,60
    syscall
atoi:
    xor eax,eax
.loop:
    movzx edx,byte [rcx]
    test edx,edx
    jz .done
    cmp edx,'0'
    jb .done
    cmp edx,'9'
    ja .done
    imul rax,10
    lea rax,[rax+rdx-48]
    inc rcx
    jmp .loop
.done:
    ret
