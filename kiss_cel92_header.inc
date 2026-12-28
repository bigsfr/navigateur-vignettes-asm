; Modern KiSS color cell, 32-bit straight BGRA. Shared strict header gate.
; rcx=prefix, rdx=available bytes, r8=whole file length, eax=1/0.
; On success edx=W, r8d=H. No payload reads; limit equals whole-file path.
; 21h per color CEL spec; 20h + 32 bpp observed GIMP 3.0.4 exporter.
%ifndef KISS_CEL92_HEADER
%define KISS_CEL92_HEADER 1
section .text
KissCelHeader92:
    cmp rdx,32
    jb .no
    cmp dword [rcx],0x5353694b ; KiSS
    jne .no
    movzx eax,word [rcx+4]
    cmp eax,0x2021
    je .mark
    cmp eax,0x2020
    jne .no
.mark:
    cmp word [rcx+6],0
    jne .no
    mov rax,[rcx+16]
    or rax,[rcx+24]
    jnz .no
    movzx r9d,word [rcx+8]
    movzx r10d,word [rcx+10]
    test r9d,r9d
    jz .no
    test r10d,r10d
    jz .no
    cmp r9d,16384
    ja .no
    cmp r10d,16384
    ja .no
    mov eax,r9d
    imul rax,r10
    cmp rax,16777208 ; total <= 64 MiB with the 32-byte header
    ja .no
    lea rax,[rax*4+32]
    cmp rax,r8
    jne .no
    mov edx,r9d
    mov r8d,r10d
    mov eax,1
    ret
.no:
    xor eax,eax
    ret
%endif
