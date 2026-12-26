; All paths entered from RetroCore with its standard ABI.
At76Tiny:
    cmp r14,37
    jb RetroCore.fail
    movzx eax,byte [rbx]
    cmp eax,5
    ja RetroCore.fail
    mov edi,1
    cmp eax,3
    jb .res
    sub eax,3
    mov edi,5
.res:
    mov [rbp+RL_RES],rax
    mov ecx,[rbp+RL_CTX]
    cmp ecx,49
    je .header
    cmp ecx,57
    jb .plainalias
    cmp edi,5
    jne RetroCore.fail
    sub ecx,7
.plainalias:
    sub ecx,50
    cmp ecx,eax
    jne RetroCore.fail
.header:
    mov [rbp+RL_AUX1],rdi
    lea rsi,[rdi+36]
    cmp rsi,r14
    ja RetroCore.fail
    movzx r8d,word [rbx+rdi+32]
    rol r8w,8
    add r8,rsi
    mov [rbp+RL_OFF2],r8
    movzx eax,word [rbx+rdi+34]
    rol ax,8
    lea rdx,[r8+rax*2]
    cmp rdx,r14
    jne RetroCore.fail
    mov qword [rbp+RL_WORKNEED],64000
    call RSTDims
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .unpack
    call RMonoPolarity
.unpack:
    mov rsi,[rbp+RL_AUX1]
    add rsi,36
    mov r8,[rbp+RL_OFF2]
    mov r9,r8
    mov rdi,[r15+INF_WORKPTR]
    xor r12d,r12d
.token:
    cmp rsi,r8
    jae .done
    movsx eax,byte [rbx+rsi]
    inc rsi
    mov r11d,1
    test eax,eax
    js .literal
    cmp eax,1
    ja .shortrep
    mov r11d,eax
    lea rdx,[rsi+2]
    cmp rdx,r8
    ja RetroCore.fail
    movzx eax,word [rbx+rsi]
    rol ax,8
    mov rsi,rdx
    test eax,eax
    jz RetroCore.fail
    jmp .check
.literal:
    neg eax
    jmp .check
.shortrep:
    xor r11d,r11d
.check:
    mov ecx,eax
    add r12d,eax
    cmp r12d,16000
    ja RetroCore.fail
    test r11d,r11d
    jnz .copy
    lea rdx,[r9+2]
    cmp rdx,r14
    ja RetroCore.fail
    mov ax,[rbx+r9]
    mov r9,rdx
    rep stosw
    jmp .token
.copy:
    lea rdx,[r9+rcx*2]
    cmp rdx,r14
    ja RetroCore.fail
    mov r10,rsi
    lea rsi,[rbx+r9]
    rep movsw
    mov rsi,r10
    mov r9,rdx
    jmp .token
.done:
    cmp r12d,16000
    jne RetroCore.fail
    cmp r9,r14
    jne RetroCore.fail
    mov rsi,[r15+INF_WORKPTR]
    lea r13,[rsi+32000]
    mov [rbp+RL_SRCPTR],r13
    xor r8d,r8d
.group:
    xor r9d,r9d
.column:
    lea rdi,[r13+r8*2]
    lea rdi,[rdi+r9*8]
    mov ecx,200
.row:
    movsw
    add rdi,158
    dec ecx
    jnz .row
    inc r9d
    cmp r9d,20
    jb .column
    inc r8d
    cmp r8d,4
    jb .group
    call RRenderST
    mov eax,1
    jmp RetroCore.ret

At76Stad:
    cmp r14,8
    jb RetroCore.fail
    cmp dword [rbx],'pM85'
    je .head
    cmp dword [rbx],'pM86'
    jne RetroCore.fail
.head:
    mov al,[rbx+4]
    cmp al,[rbx+6]
    je RetroCore.fail
    mov qword [rbp+RL_RES],2
    mov qword [rbp+RL_WORKNEED],32000
    call RSTDims
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov rdi,[r15+INF_WORKPTR]
    mov [rbp+RL_SRCPTR],rdi
    mov dword [rbp-1536],0xffffffff
    mov dword [rbp-1532],0xff000000
    mov esi,7
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
.packet:
    cmp rsi,r14
    jae RetroCore.fail
    mov al,[rbx+rsi]
    inc rsi
    mov ecx,1
    cmp al,[rbx+4]
    je .pack
    cmp al,[rbx+6]
    jne .write
    cmp rsi,r14
    jae RetroCore.fail
    mov al,[rbx+rsi]
    inc rsi
    jmp .count
.pack:
    mov al,[rbx+5]
.count:
    cmp rsi,r14
    jae RetroCore.fail
    movzx ecx,byte [rbx+rsi]
    inc rsi
    inc ecx
.write:
    add r9d,ecx
    cmp r9d,32000
    ja RetroCore.fail
    cmp byte [rbx+3],'6'
    je .vertical
    rep stosb
    jmp .next
.vertical:
    mov [rdi+r10],al
    add r10d,80
    cmp r10d,32000
    jb .vnext
    inc r11d
    mov r10d,r11d
.vnext:
    dec ecx
    jnz .vertical
.next:
    cmp r9d,32000
    jb .packet
    cmp rsi,r14
    jne RetroCore.fail
    jmp At76Render

At76Dali:
    cmp r14,38
    jb RetroCore.fail
    cmp r14,40100
    ja RetroCore.fail
    mov esi,32
    call .number
    jc RetroCore.fail
    cmp eax,8000
    ja RetroCore.fail
    mov r12d,eax
    call .number
    jc RetroCore.fail
    lea ecx,[r12*4]
    cmp eax,ecx
    jne RetroCore.fail
    lea r13,[rsi+r12]
    lea rdx,[r13+rax]
    cmp rdx,r14
    jne RetroCore.fail
    mov [rbp+RL_POS],rsi
    mov eax,[rbp+RL_CTX]
    sub eax,54
    mov [rbp+RL_RES],rax
    mov qword [rbp+RL_WORKNEED],32000
    call RSTDims
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov qword [rbp+RL_AUX1],0
    call RAtariPalette
    cmp qword [rbp+RL_RES],2
    jne .start
    mov dword [rbp-1536],0xffffffff
    mov dword [rbp-1532],0xff000000
.start:
    mov rsi,[rbp+RL_POS]
    mov rdi,[r15+INF_WORKPTR]
    mov [rbp+RL_SRCPTR],rdi
    xor r8d,r8d
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
.token:
    cmp r11d,r12d
    jae .done
    movzx ecx,byte [rbx+rsi]
    inc rsi
    test ecx,ecx
    jnz .count
    mov ecx,256
.count:
    add r8d,ecx
    cmp r8d,8000
    ja RetroCore.fail
    mov eax,[rbx+r13]
    add r13,4
.scatter:
    mov [rdi+r9],eax
    add r9d,160
    cmp r9d,32000
    jb .advance
    add r10d,4
    mov r9d,r10d
.advance:
    dec ecx
    jnz .scatter
    inc r11d
    jmp .token
.done:
    cmp r8d,8000
    jne RetroCore.fail
    jmp At76Render
.number:
    xor eax,eax
    xor ecx,ecx
.digit:
    cmp rsi,r14
    jae .bad
    movzx edx,byte [rbx+rsi]
    inc rsi
    cmp edx,13
    je .cr
    cmp edx,10
    je .end
    sub edx,'0'
    cmp edx,9
    ja .bad
    inc ecx
    cmp ecx,5
    ja .bad
    imul eax,10
    add eax,edx
    jmp .digit
.cr:
    cmp rsi,r14
    jae .bad
    cmp byte [rbx+rsi],10
    jne .bad
    inc rsi
.end:
    test eax,eax
    jz .bad
    clc
    ret
.bad:
    stc
    ret
At76Render:
    call RRenderST
    mov eax,1
    jmp RetroCore.ret

; CA compressed: the header and extension have already matched At73Raw.
At76Ca:
    lea rsi,[r12+4]
    cmp rsi,r14
    ja RetroCore.fail
    mov [rbp+RL_RES],rax
    mov qword [rbp+RL_WORKNEED],32000
    call RSTDims
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
    mov rdi,[r15+INF_WORKPTR]
    mov [rbp+RL_SRCPTR],rdi
    mov al,[rbx+r12+1]
    mov ecx,32000
    rep stosb
    mov rdi,[rbp+RL_SRCPTR]
    movzx r8d,word [rbx+r12+2]
    rol r8w,8
    and r8d,0x7fff
    cmp r8d,32000
    ja RetroCore.fail
    lea rsi,[r12+4]
    test r8d,r8d
    jz .finished
    xor r9d,r9d
    xor r10d,r10d
    xor r11d,r11d
.packet:
    cmp rsi,r14
    jae RetroCore.fail
    mov ecx,1
    mov al,[rbx+rsi]
    inc rsi
    cmp al,[rbx+r12]
    jne .store
    cmp rsi,r14
    jae RetroCore.fail
    mov al,[rbx+rsi]
    inc rsi
    cmp al,[rbx+r12]
    je .store
    cmp al,2
    je .delta
    ja .short
    test al,al
    jz .byte
    lea rdx,[rsi+2]
    cmp rdx,r14
    ja RetroCore.fail
    movzx ecx,word [rbx+rsi]
    rol cx,8
    mov rsi,rdx
    jmp .value
.byte:
    cmp rsi,r14
    jae RetroCore.fail
    movzx ecx,byte [rbx+rsi]
    inc rsi
    jmp .value
.short:
    movzx ecx,al
.value:
    cmp rsi,r14
    jae RetroCore.fail
    mov al,[rbx+rsi]
    inc rsi
    inc ecx
    jmp .store
.delta:
    cmp rsi,r14
    jae RetroCore.fail
    movzx ecx,byte [rbx+rsi]
    inc rsi
    test ecx,ecx
    jz .finished
    cmp rsi,r14
    jae RetroCore.fail
    shl ecx,8
    mov cl,[rbx+rsi]
    inc rsi
    inc ecx
    mov al,[rbx+r12+1]
.store:
    add r11d,ecx
    cmp r11d,32000
    ja RetroCore.fail
.next:
    mov [rdi+r9],al
    add r9d,r8d
    cmp r9d,32000
    jb .ok
    inc r10d
    mov r9d,r10d
.ok:
    dec ecx
    jnz .next
    cmp r11d,32000
    jb .packet
    cmp rsi,r14
    je .finished
    ; A writer may append the explicit terminator after the last pixel.
    lea rax,[rsi+3]
    cmp rax,r14
    jne RetroCore.fail
    mov al,[rbx+r12]
    cmp al,2
    je RetroCore.fail
    cmp [rbx+rsi],al
    jne RetroCore.fail
    cmp word [rbx+rsi+1],2
    jne RetroCore.fail
    add rsi,3
.finished:
    cmp rsi,r14
    jne RetroCore.fail
    ; Reuse existing CA palette and polarity (4 entries for medium).
    jmp At73Raw.palette
