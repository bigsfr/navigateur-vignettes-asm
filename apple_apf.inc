; IIgs Apple Preferred Format. Sole MAIN block, 320 mode and table per SCB.
; Only volatile registers. PackBytes produces one bounded 160-byte stack row.
RM_ENTRY DecodeAppleApf,16,'A'
    cmp qword [rbp+RM_LEN],19
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    mov eax,[rcx]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    cmp byte [rcx+4],4
    jne RMFail
    cmp dword [rcx+5],'MAIN'
    jne RMFail
    cmp word [rcx+9],0          ; no 640/unknown master mode
    jne RMFail
    cmp word [rcx+11],320
    jne RMFail
    movzx eax,word [rcx+13]
    dec eax
    cmp eax,15
    ja RMFail
    inc eax
    mov [rbp+RM_COUNT],rax
    shl eax,5
    add eax,15
    lea rdx,[rax+2]
    cmp rdx,[rbp+RM_LEN]
    ja RMFail
    movzx eax,word [rcx+rax]
    test eax,eax
    jz RMFail
    cmp eax,1024
    ja RMFail
    mov [rbp+RM_H],rax
    mov [rbp+RM_LEFT],rdx       ; row directory offset
    lea rdx,[rdx+rax*4]
    cmp rdx,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_POS],rdx
    mov qword [rbp+RM_W],320
    call RMCheck
    cmp eax,1
    jne RMExit
    mov qword [rbp+RM_Y],0
.row:
    mov rcx,[rbp+RM_BUF]
    mov rax,[rbp+RM_Y]
    mov rdx,[rbp+RM_LEFT]
    lea rdx,[rdx+rax*4]
    movzx eax,word [rcx+rdx+2]
    test eax,0xffd0             ; allow 320 fill + palette 0..15
    jnz RMFail
    mov [rbp+RM_AUXA],eax
    and eax,15
    cmp eax,[rbp+RM_COUNT]
    jae RMFail
    movzx edx,word [rcx+rdx]
    add rdx,[rbp+RM_POS]
    cmp rdx,[rbp+RM_LEN]
    ja RMFail
    mov [rbp+RM_END],rdx
    shl eax,5
    add eax,15
    call RMShrPal
    mov r8,[rbp+RM_BUF]
    mov r9,[rbp+RM_END]
    add r9,r8
    add r8,[rbp+RM_POS]
    lea r10,[rbp-2000]          ; scratch before palette
    lea r11,[r10+160]
.cmd:
    cmp r8,r9
    jae .eol
    movzx eax,byte [r8]
    inc r8
    mov ecx,eax
    and ecx,63
    inc ecx
    shr eax,6
    cmp eax,2
    jb .one
    shl ecx,2
.one:
    lea rdx,[r10+rcx]
    cmp rdx,r11
    ja RMFail
    test eax,eax
    jz .literal
    cmp eax,2
    je .quad
    cmp r8,r9
    jae RMFail
    mov dl,[r8]
    inc r8
.repeat:
    mov [r10],dl
    inc r10
    dec ecx
    jnz .repeat
    jmp .cmd
.literal:
    lea rdx,[r8+rcx]
    cmp rdx,r9
    ja RMFail
.copy:
    mov dl,[r8]
    inc r8
    mov [r10],dl
    inc r10
    dec ecx
    jnz .copy
    jmp .cmd
.quad:
    lea rdx,[r8+4]
    cmp rdx,r9
    ja RMFail
    mov edx,[r8]
    add r8,4
.q:
    mov [r10],edx
    add r10,4
    sub ecx,4
    jnz .q
    jmp .cmd
.eol:
    cmp r10,r11
    jne RMFail
    mov rax,[rbp+RM_END]
    mov [rbp+RM_POS],rax
    lea r8,[rbp-2000]
    lea r9,[rbp-RM_PALBASE]
    mov r10,[rbp+RM_OUTCUR]
    xor ecx,ecx
    mov r11d,160
.pix:
    movzx edx,byte [r8]
    inc r8
    mov eax,edx
    shr eax,4
    test eax,eax
    jnz .a
    test dword [rbp+RM_AUXA],32
    cmovnz eax,ecx
.a:
    mov ecx,eax
    mov eax,[r9+rax*4]
    mov [r10],eax
    and edx,15
    jnz .b
    test dword [rbp+RM_AUXA],32
    cmovnz edx,ecx
.b:
    mov ecx,edx
    mov eax,[r9+rdx*4]
    mov [r10+4],eax
    add r10,8
    dec r11d
    jnz .pix
    mov [rbp+RM_OUTCUR],r10
    inc qword [rbp+RM_Y]
    mov rax,[rbp+RM_Y]
    cmp rax,[rbp+RM_H]
    jb .row
    mov rax,[rbp+RM_POS]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    jmp RMOk
