; Harnais Linux avif3 v48 integre (memes sources que main.asm) : harness fichier.avif sortie.bin
; sortie : u32 code, u32 w, u32 h, u32 trace_len, YUV crop, trace (8*u32/ev)
; code : 0 ok, 1 non supporte, 2 corrompu, 3 args, 100+ erreur harnais/parse
bits 64
global _start
default rel
%include "../../avif.inc"
%include "../../avif2.inc"
%include "../../av1_tables.inc"
%include "../../avif3.inc"

section .bss
filebuf: resb 16777216
info:    resb 4096
work:    resb 67108864
outy:    resb 16777216
outu:    resb 4194304
outv:    resb 4194304
trace:   resb 1048576*32
params:  resb 80
hdr:     resb 16

section .text
_start:
    mov rax,[rsp]               ; argc
    cmp rax,3
    jb .exit2
    mov rsi,[rsp+16]            ; argv[1]
    mov rdi,rsi
    xor esi,esi                 ; O_RDONLY
    mov eax,2                   ; open
    syscall
    test rax,rax
    js .exit2
    mov r12,rax                 ; fd
    xor r13d,r13d               ; len
.readloop:
    lea rsi,[filebuf]
    add rsi,r13
    mov edx,16777216
    sub rdx,r13
    jz .readdone
    mov rdi,r12
    xor eax,eax                 ; read
    syscall
    test rax,rax
    jle .readdone
    add r13,rax
    jmp .readloop
.readdone:
    mov rdi,r12
    mov eax,3                   ; close
    syscall
    ; AvifParse
    lea rcx,[filebuf]
    mov rdx,r13
    lea r8,[info]
    sub rsp,40
    call AvifParse
    add rsp,40
    test eax,eax
    jnz .parseerr
    ; params
    lea rax,[info]
    mov [params],rax
    lea rax,[filebuf]
    mov [params+8],rax
    mov [params+16],r13
    lea rax,[work]
    mov [params+24],rax
    mov qword [params+32],67108864
    lea rax,[outy]
    mov [params+40],rax
    lea rax,[outu]
    mov [params+48],rax
    lea rax,[outv]
    mov [params+56],rax
    lea rax,[trace]
    mov [params+64],rax
    mov dword [params+72],1048576
    mov dword [params+76],0
    lea rcx,[params]
    sub rsp,40
    call Av1TileDecode
    add rsp,40
    mov r14d,eax                ; code
    ; ouvrir sortie
    mov rdi,[rsp+24]            ; argv[2]
    mov esi,0x241               ; O_WRONLY|O_CREAT|O_TRUNC
    mov edx,0x1A4               ; 0644
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    mov [hdr],r14d
    mov eax,[info+AV_FRAME_W]
    mov [hdr+4],eax
    mov eax,[info+AV_FRAME_H]
    mov [hdr+8],eax
    mov eax,[params+76]
    mov [hdr+12],eax
    mov rdi,r12
    lea rsi,[hdr]
    mov edx,16
    call .writeall
    test r14d,r14d
    jnz .writetrace
    ; Y
    mov eax,[info+AV_FRAME_W]
    imul eax,[info+AV_FRAME_H]
    mov rdi,r12
    lea rsi,[outy]
    mov edx,eax
    call .writeall
    cmp dword [info+AV_MONO],0
    jne .writetrace
    mov eax,[info+AV_FRAME_W]
    inc eax
    shr eax,1
    mov ecx,[info+AV_FRAME_H]
    inc ecx
    shr ecx,1
    imul eax,ecx
    mov r15d,eax
    mov rdi,r12
    lea rsi,[outu]
    mov edx,r15d
    call .writeall
    mov rdi,r12
    lea rsi,[outv]
    mov edx,r15d
    call .writeall
.writetrace:
    mov eax,[params+76]
    shl eax,5
    mov rdi,r12
    lea rsi,[trace]
    mov edx,eax
    call .writeall
    mov rdi,r12
    mov eax,3
    syscall
    xor edi,edi
    mov eax,60
    syscall
.parseerr:
    add eax,100
    mov r14d,eax
    mov rdi,[rsp+24]
    mov esi,0x241
    mov edx,0x1A4
    mov eax,2
    syscall
    test rax,rax
    js .exit2
    mov r12,rax
    mov [hdr],r14d
    mov dword [hdr+4],0
    mov dword [hdr+8],0
    mov dword [hdr+12],0
    mov rdi,r12
    lea rsi,[hdr]
    mov edx,16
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
.writeall:                      ; rdi=fd rsi=buf rdx=len, preserve r12-r15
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

