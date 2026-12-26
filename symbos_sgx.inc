; SGX uncompressed and forward ZX0 compressed chunks. Two passes: verify
; all source/destination regions before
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
    mov qword [rbp+RM_AUXC],0     ; aggregate uncompressed bytes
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
    mov r9d,eax
    and r9d,128
    mov [rbp+RM_AUXB],r9
    and eax,127
    test eax,eax
    jz RMFail
    cmp eax,64
    ja RMFail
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
    cmp qword [rbp+RM_AUXB],0
    jne .compressed
    add rax,r8
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_POS],rax
    add rcx,r8
    mov [rbp+RM_P4],rcx          ; pointer to part scan line
    jmp .raster
.compressed:
    ; SymbOS block <=63 KiB. 2-byte block size then final four raw
    ; bytes, zero prefix count, and a standard forward ZX0 v2 stream.
    cmp rax,5
    jb RMFail
    cmp rax,64512
    ja RMFail
    mov [rbp+RM_P5],rax
    add [rbp+RM_AUXC],rax
    cmp qword [rbp+RM_AUXC],67108864
    ja RMFail
    lea rax,[r8+2]
    cmp rax,[rbp+RM_LEN]
    ja RMFail
    movzx edx,word [rcx+r8]
    cmp edx,7
    jb RMFail
    lea r9,[rax+rdx]
    cmp r9,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_POS],r9
    cmp word [rcx+rax+4],0
    jne RMFail
    mov rdx,[rbp+RM_P5]
    cmp rdx,[rbp+RM_WORKNEED]
    jbe .worksize
    mov [rbp+RM_WORKNEED],rdx
.worksize:
    cmp qword [rbp+RM_MODE],0
    je .raster
    lea rcx,[rcx+rax]
    mov [rbp+RM_P6],rcx
    add rcx,6
    mov rdx,[rbp+RM_BUF]
    add rdx,r9
    mov r8,[rbp+RM_INFO]
    mov r8,[r8+INF_WORKPTR]
    mov [rbp+RM_P4],r8
    mov r9,[rbp+RM_P5]
    sub r9,4
    call SgxZx0Forward82
    test eax,eax
    jz RMFail
    mov rcx,[rbp+RM_P6]
    mov eax,[rcx]
    mov rcx,[rbp+RM_P4]
    mov rdx,[rbp+RM_P5]
    mov [rcx+rdx-4],eax
.raster:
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
    mov rdx,[rbp+RM_AUXC]
    shl rdx,1
    call RMCharge
    test eax,eax
    jz RMFail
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

; SgxZx0Forward82(rcx=input start,rdx=end exclusive,r8=output,r9=size)
; Standard forward ZX0 v2 by Einar Saukas. Separate bounded implementation
; based on the published bitstream description. No prefix, reverse or classic.
; All lengths bounded, exact EOF and input consumption, overlap copied forward.
SgxZx0Forward82:
    push rbx
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov rsi,rcx
    mov r12,rdx
    mov r13,r8
    mov r15,r8
    lea r14,[r8+r9]
    xor r10d,r10d             ; control bit mask
    xor r11d,r11d             ; current control byte
    mov ebx,1                 ; last distance
.literal:
    xor ecx,ecx
    call .gamma
    jc .bad
    mov r8,r12
    sub r8,rsi
    cmp rdx,r8
    ja .bad
    mov r8,r14
    sub r8,r15
    cmp rdx,r8
    ja .bad
.litcopy:
    mov al,[rsi]
    mov [r15],al
    inc rsi
    inc r15
    dec edx
    jnz .litcopy
    call .bit
    jc .bad
    test eax,eax
    jnz .newdistance
    xor ecx,ecx
    call .gamma
    jc .bad
    jmp .copy
.newdistance:
    mov ecx,1                 ; v2 inverted offset high gamma
    call .gamma
    jc .bad
    cmp edx,256
    je .endstream
    ja .bad
    cmp rsi,r12
    jae .bad
    movzx eax,byte [rsi]
    inc rsi
    mov ebx,edx
    shl ebx,7
    mov ecx,eax
    shr ecx,1
    sub ebx,ecx
    test ebx,ebx
    jz .bad
    xor ecx,ecx
    mov edx,1
    test al,1                 ; first length control in offset low bit
    jnz .newlength
    call .gamma_more
    jc .bad
.newlength:
    inc edx
.copy:
    mov r8,r15
    sub r8,r13
    cmp rbx,r8
    ja .bad
    mov r8,r14
    sub r8,r15
    cmp rdx,r8
    ja .bad
    mov r9,r15
    sub r9,rbx
.copyloop:
    mov al,[r9]
    mov [r15],al
    inc r15
    inc r9
    dec edx
    jnz .copyloop
    call .bit
    jc .bad
    test eax,eax
    jnz .newdistance
    jmp .literal
.endstream:
    cmp r15,r14
    jne .bad
    cmp rsi,r12
    jne .bad
    mov eax,1
    jmp .return
.bad:
    xor eax,eax
.return:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rbx
    ret
.gamma:
    mov edx,1
.gamma_control:
    call .bit
    jc .gamma_bad
    test eax,eax
    jnz .gamma_ok
.gamma_more:
    call .bit
    jc .gamma_bad
    xor eax,ecx
    shl edx,1
    or edx,eax
    cmp edx,65536
    ja .gamma_bad
    jmp .gamma_control
.gamma_ok:
    clc
    ret
.gamma_bad:
    stc
    ret
.bit:
    shr r10d,1
    jnz .havebit
    cmp rsi,r12
    jae .bitbad
    movzx r11d,byte [rsi]
    inc rsi
    mov r10d,128
.havebit:
    xor eax,eax
    test r10d,r11d
    setnz al
    clc
    ret
.bitbad:
    stc
    ret
