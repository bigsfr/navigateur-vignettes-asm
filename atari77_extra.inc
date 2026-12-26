; Additional Atari raster paths: ComputerEyes 1/2, Falcon COKE, IMDC.
At77Extra:
    mov eax,[rbp+RL_CTX]
    cmp eax,72
    je .coke
    cmp eax,70
    jne .unsupported
    cmp r14,22
    jb RetroCore.fail
    cmp dword [rbx],'EYES'
    jne RetroCore.fail
    movzx edx,word [rbx+4]
    rol dx,8
    sub eax,70
    cmp eax,edx
    jne RetroCore.fail
    mov qword [rbp+RL_H],200
    mov qword [rbp+RL_W],320
    test eax,eax
    jnz .ce2
    cmp r14,192022
    jne RetroCore.fail
    jmp .eyedims
.ce2:
    cmp r14,256022
    jne RetroCore.fail
    mov qword [rbp+RL_W],640
.eyedims:
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov rdi,[rbp+RL_OUTCUR]
    lea rsi,[rbx+22]
    xor r12d,r12d
.eye_y:
    xor r13d,r13d
.eye_x:
    imul r8,r13,200
    add r8,r12
    cmp qword [rbp+RL_CTX],71
    je .eye_word
    movzx eax,byte [rsi+r8]
    movzx ecx,byte [rsi+r8+64000]
    movzx edx,byte [rsi+r8+128000]
    and eax,63
    and ecx,63
    and edx,63
    ; 6-bit channel expansion by bit replication.
    mov r9d,eax
    shl eax,2
    shr r9d,4
    or eax,r9d
    shl eax,16
    mov r9d,ecx
    shl ecx,2
    shr r9d,4
    or ecx,r9d
    shl ecx,8
    or eax,ecx
    mov r9d,edx
    shl edx,2
    shr r9d,4
    or edx,r9d
    or eax,edx
    jmp .eye_put
.eye_word:
    movzx edx,word [rsi+r8*2]
    rol dx,8
    ; BGR555, converted to RGB555 first (shared below).
    mov eax,edx
    and eax,31
    shl eax,10
    mov ecx,edx
    and ecx,0x3e0
    or eax,ecx
    shr edx,10
    and edx,31
    or eax,edx
    mov edx,eax
    xor r10d,r10d
    call .expandword
.eye_put:
    or eax,0xff000000
    stosd
    inc r13d
    cmp r13,[rbp+RL_W]
    jb .eye_x
    inc r12d
    cmp r12,200
    jb .eye_y
    mov eax,1
    jmp RetroCore.ret
.coke:
    cmp r14,18
    jb RetroCore.fail
    mov rax,0x726f6620454b4f43 ; "COKE for"
    cmp qword [rbx],rax
    jne RetroCore.fail
    cmp dword [rbx+8],0x2e74616d
    jne RetroCore.fail
    movzx eax,word [rbx+12]
    rol ax,8
    mov [rbp+RL_W],rax
    movzx eax,word [rbx+14]
    rol ax,8
    mov [rbp+RL_H],rax
    movzx ecx,word [rbx+16]
    rol cx,8
    cmp ecx,18
    jne .unsupported
    mov [rbp+RL_POS],rcx
    imul rax,[rbp+RL_W]
    lea rax,[rcx+rax*2]
    cmp rax,r14
    jne RetroCore.fail
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov rdx,[rbp+RL_TMP]
    shl rdx,2
    mov rcx,r15
    call BudgetCharge
    test eax,eax
    jz RetroCore.ret
    mov rdi,[rbp+RL_OUTCUR]
    mov rsi,rbx
    add rsi,[rbp+RL_POS]
    mov r12,[rbp+RL_TMP]
    mov r10d,1                  ; RGB565
.cokepix:
    movzx edx,word [rsi]
    rol dx,8
    add rsi,2
    call .expandword
    or eax,0xff000000
    stosd
    dec r12
    jnz .cokepix
    mov eax,1
    jmp RetroCore.ret
.expandword:
    mov eax,edx
    and eax,31
    mov r9d,eax
    shl eax,3
    shr r9d,2
    or eax,r9d
    mov ecx,edx
    shr ecx,5
    test r10d,r10d
    jnz .g6
    and ecx,31
    mov r9d,ecx
    shl ecx,3
    shr r9d,2
    jmp .gdone
.g6:
    and ecx,63
    mov r9d,ecx
    shl ecx,2
    shr r9d,4
.gdone:
    or ecx,r9d
    shl ecx,8
    or eax,ecx
    mov ecx,10
    add ecx,r10d
    shr edx,cl
    and edx,31
    mov r9d,edx
    shl edx,3
    shr r9d,2
    or edx,r9d
    shl edx,16
    or eax,edx
    ret
.unsupported:
    mov eax,4
    jmp RetroCore.ret
