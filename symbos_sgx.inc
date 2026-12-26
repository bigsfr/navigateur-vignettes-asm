; SGX uncompressed. Two passes: verify all source/destination regions before
; reading a single pixel; then render into the bounded full-size caller buffer.
section .text
RM_ENTRY DecodeSymbosGraphic,14,'S'
    mov rcx,[rbp+RM_BUF]
    mov rdx,[rbp+RM_LEN]
    cmp rdx,67108864
    ja RMFail
    ; A binary AMSDOS preamble is optional. Validate type, non-zero checksum
    ; and the declared 24-bit payload size. Never inspect a sibling file.
    cmp rdx,128
    jbe .begin
    cmp byte [rcx],15
    ja .begin
    cmp byte [rcx+18],2
    jne .begin
    xor eax,eax
    xor r8d,r8d
.sum:
    movzx r9d,byte [rcx+r8]
    add eax,r9d
    inc r8d
    cmp r8d,67
    jb .sum
    test eax,eax
    jz .begin
    cmp ax,[rcx+67]
    jne .begin
    mov eax,[rcx+64]
    and eax,0xffffff
    add eax,128
    cmp rax,rdx
    jne RMFail
    mov qword [rbp+RM_DATAOFF],128
.begin:
    mov qword [rbp+RM_MODE],0
.pass:
    mov rax,[rbp+RM_DATAOFF]
    mov [rbp+RM_POS],rax
    mov qword [rbp+RM_X],0
    mov qword [rbp+RM_Y],0
    mov qword [rbp+RM_P3],0      ; common height in current row
    mov qword [rbp+RM_COUNT],0
.chunk:
    mov rdx,[rbp+RM_POS]
    cmp rdx,[rbp+RM_LEN]
    je .end
    ja RMFail
    mov rcx,[rbp+RM_BUF]
    movzx eax,byte [rcx+rdx]
    lea r8,[rdx+3]
    cmp r8,[rbp+RM_LEN]
    ja RMFail
    test eax,eax
    jz .eof
    cmp eax,255
    je .line
    inc qword [rbp+RM_COUNT]
    cmp qword [rbp+RM_COUNT],65536
    ja RMFail
    cmp eax,64
    ja RMFail                   ; ZX0 compressed not yet supported
    je .extended
    mov [rbp+RM_STRIDE],rax
    movzx eax,byte [rcx+rdx+1]
    mov [rbp+RM_P1],rax          ; part width
    movzx eax,byte [rcx+rdx+2]
    mov [rbp+RM_P2],rax          ; part height
    mov qword [rbp+RM_AUXA],4    ; pixels per byte
    jmp .validate
.extended:
    lea r8,[rdx+8]
    cmp r8,[rbp+RM_LEN]
    ja RMFail
    movzx eax,word [rcx+rdx+2]
    test eax,eax
    jz RMFail
    cmp eax,255
    ja RMFail
    mov [rbp+RM_STRIDE],rax
    movzx eax,word [rcx+rdx+4]
    mov [rbp+RM_P1],rax
    movzx eax,word [rcx+rdx+6]
    mov [rbp+RM_P2],rax
    mov al,[rcx+rdx+1]
    mov qword [rbp+RM_AUXA],4
    test al,al
    jz .validate
    cmp al,5
    jne RMFail
    test byte [rbp+RM_STRIDE],1
    jnz RMFail
    mov qword [rbp+RM_AUXA],2
.validate:
    mov rax,[rbp+RM_P1]
    test eax,eax
    jz RMFail
    mov rdx,[rbp+RM_STRIDE]
    imul rdx,[rbp+RM_AUXA]
    cmp rax,rdx
    ja RMFail
    cmp qword [rbp+RM_P2],0
    je RMFail
    cmp qword [rbp+RM_X],0
    jne .sameheight
    mov rax,[rbp+RM_P2]
    mov [rbp+RM_P3],rax
.sameheight:
    mov rax,[rbp+RM_P2]
    cmp rax,[rbp+RM_P3]
    jne RMFail
    imul rax,[rbp+RM_STRIDE]
    add rax,r8
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_POS],rax
    add rcx,r8
    mov [rbp+RM_P4],rcx          ; pointer to part scan line
    mov rax,[rbp+RM_P1]
    add rax,[rbp+RM_X]
    cmp rax,16384
    ja RMFail
    cmp qword [rbp+RM_MODE],0
    je .advance
    mov qword [rbp+RM_I],0
.row:
    mov rax,[rbp+RM_I]
    add rax,[rbp+RM_Y]
    imul rax,[rbp+RM_W]
    add rax,[rbp+RM_X]
    mov rcx,[rbp+RM_OUTCUR]
    lea r8,[rcx+rax*4]
    mov r9,[rbp+RM_P4]
    xor r10d,r10d
.pixel:
    mov eax,r10d
    cmp qword [rbp+RM_AUXA],2
    je .p16
    shr eax,2
    movzx edx,byte [r9+rax]
    mov ecx,r10d
    not ecx
    and ecx,3
    shr edx,cl
    mov eax,edx
    shr edx,4
    and edx,1
    and eax,1
    lea eax,[rdx+rax*2]
    lea rcx,[SgxPal4]
    jmp .put
.p16:
    shr eax,1
    movzx eax,byte [r9+rax]
    test r10b,1
    jnz .nibble
    shr eax,4
.nibble:
    and eax,15
    lea rcx,[SgxPal16]
.put:
    mov eax,[rcx+rax*4]
    mov [r8+r10*4],eax
    inc r10d
    cmp r10,[rbp+RM_P1]
    jb .pixel
    mov rax,[rbp+RM_STRIDE]
    add [rbp+RM_P4],rax
    inc qword [rbp+RM_I]
    mov rax,[rbp+RM_I]
    cmp rax,[rbp+RM_P2]
    jb .row
.advance:
    mov rax,[rbp+RM_P1]
    add [rbp+RM_X],rax
    jmp .chunk
.eof:
    cmp r8,[rbp+RM_LEN]
    jne RMFail
    jmp .end
.line:
    mov [rbp+RM_POS],r8
    cmp qword [rbp+RM_X],0
    je RMFail
    call .endrow
    jc RMFail
    jmp .chunk
.end:
    cmp qword [rbp+RM_X],0
    je .height
    call .endrow
    jc RMFail
.height:
    cmp qword [rbp+RM_Y],0
    je RMFail
    cmp qword [rbp+RM_MODE],0
    jne RMOk
    mov rax,[rbp+RM_Y]
    mov [rbp+RM_H],rax
    call RMCheck
    cmp eax,1
    jne RMExit
    mov qword [rbp+RM_MODE],1
    jmp .pass
.endrow:
    mov rax,[rbp+RM_X]
    cmp qword [rbp+RM_W],0
    jne .compare
    mov [rbp+RM_W],rax
.compare:
    cmp rax,[rbp+RM_W]
    jne .invalid
    mov rax,[rbp+RM_P3]
    add rax,[rbp+RM_Y]
    cmp rax,16384
    ja .invalid
    mov [rbp+RM_Y],rax
    mov qword [rbp+RM_X],0
    clc
    ret
.invalid:
    stc
    ret
section .rodata
align 4
SgxPal4: dd 0xffffffff,0xff000000,0xffaaaaaa,0xff555555
SgxPal16: dd 0xffffff80,0xff000000,0xffff8000,0xff800000,0xff00ffff,0xff000080,0xff8080ff,0xff0000ff
          dd 0xffffffff,0xff008000,0xff00ff00,0xffff00ff,0xffffff00,0xff808080,0xffff8080,0xffff0000
section .text
