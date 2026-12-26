; Win64 entry via RetroCore only. No raw-content sniffing.
At73Raw:
    mov rax,[rbp+RL_CTX]
    cmp eax,42
    jne .notdoo
    cmp r14,32000
    jne RetroCore.fail
    mov eax,2
    xor r12d,r12d
    jmp .prepare
.notdoo:
    cmp eax,45
    ja .ca
    cmp r14,32128
    jne RetroCore.fail
    cmp dword [rbx],0
    jne RetroCore.fail
    sub eax,43
    mov r12d,128
    jmp .prepare
.ca:
    sub eax,46
    cmp r14,4
    jb RetroCore.fail
    cmp word [rbx],0x4143
    jne RetroCore.fail
    cmp byte [rbx+2],1
    ja RetroCore.fail
    cmp byte [rbx+3],al
    jne RetroCore.fail
    mov r12d,36
    test eax,eax
    jz .ca_size
    mov r12d,12
    cmp eax,1
    je .ca_size
    mov r12d,4
.ca_size:
    cmp byte [rbx+2],1
    je At76Ca
    lea rdx,[r12+32000]
    cmp r14,rdx
    jne RetroCore.fail
.prepare:
    mov [rbp+RL_RES],rax
    call RSTDims
    call RInitDims
    cmp eax,1
    jne RetroCore.ret
.palette:
    cmp qword [rbp+RL_RES],2
    je .mono
    ; 16 palette words (Dali or low CA), 4 in medium CA.
    mov r13d,16
    cmp r12,12
    jne .scan
    mov r13d,4
.scan:
    xor esi,esi
    xor edi,edi
.p1:
    movzx eax,word [rbx+4+rsi*2]
    rol ax,8
    test eax,0xf000
    jnz .pal_start
    test eax,0x888
    jz .next
    mov edi,1
.next:
    inc esi
    cmp esi,r13d
    jb .p1
    mov [rbp+RL_PALMODE],rdi
.pal_start:
    xor esi,esi
.p2:
    movzx eax,word [rbx+4+rsi*2]
    rol ax,8
    call RAtariWord
    mov [rbp+rsi*4-1536],eax
    inc esi
    cmp esi,r13d
    jb .p2
    jmp .draw
.mono:
    mov dword [rbp-1536],0xffffffff
    mov dword [rbp-1532],0xff000000
.draw:
    cmp qword [rbp+RL_WORKNEED],0
    jne At76Render
    lea rax,[rbx+r12]
    mov [rbp+RL_SRCPTR],rax
    call RRenderST
    mov eax,1
    jmp RetroCore.ret
