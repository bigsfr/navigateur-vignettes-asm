; Classic disk object, normal image only; never dereference serialized pointers.
RADecodeIcon:
    call RAGlowIcon
    cmp eax,-1
    je .classic
    ret
.classic:
    mov rcx,[rbp+RA_LEN]
    cmp rcx,98
    jb .fail
    mov rsi,[rbp+RA_BUF]
    cmp byte [rsi+48],1
    jb .fail
    cmp byte [rsi+48],8
    ja .unsupported
    cmp dword [rsi+22],0
    je .unsupported
    movzx eax,byte [rsi+47]    ; gadget.UserData low revision byte
    cmp eax,1
    ja .unsupported
    mov [rbp+RA_LAYOUT],rax
    mov eax,78
    cmp dword [rsi+66],0
    je .atimage
    add eax,56
.atimage:
    add eax,20
    cmp rcx,rax
    jb .fail
    sub rcx,rax
    lea rsi,[rsi+rax-20]
    cmp dword [rsi],0          ; LeftEdge,TopEdge offset unsupported
    jne .unsupported
    cmp dword [rsi+16],0
    jne .unsupported
    movzx eax,word [rsi+4]
    rol ax,8
    test ax,ax
    jle .fail
    mov [rbp+RA_W],rax
    lea edx,[eax+15]
    shr edx,4
    add edx,edx
    mov [rbp+RA_ROWBYTES],rdx
    movzx eax,word [rsi+6]
    rol ax,8
    test ax,ax
    jle .fail
    mov [rbp+RA_H],rax
    imul rdx,rax
    mov [rbp+RA_STRIDE],rdx
    imul rax,[rbp+RA_W]
    cmp rax,67108864
    ja .fail
    mov [rbp+RA_TOTALPX],rax
    movzx eax,word [rsi+8]
    rol ax,8
    cmp eax,1
    jb .fail
    cmp eax,3
    ja .unsupported
    cmp eax,3
    jne .planes
    cmp qword [rbp+RA_LAYOUT],0
    je .unsupported
.planes:
    mov [rbp+RA_PLANES],rax
    imul rax,rdx
    cmp rcx,rax
    jb .fail
    mov ecx,[rbp+RA_PLANES]
    mov eax,1
    shl eax,cl
    dec eax
    cmp byte [rsi+14],al
    jne .unsupported
    cmp byte [rsi+15],0
    jne .unsupported
    add rsi,20
    mov [rbp+RA_BODY],rsi
    call RACheck
    cmp eax,1
    jne .ret
    mov rdx,[rbp+RA_TOTALPX]
    shl rdx,2
    call RACharge
    test eax,eax
    jz .fail
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_OUTPTR]
    mov rsi,[rbp+RA_BODY]
    lea r11,[rel RAIconP1]
    cmp qword [rbp+RA_LAYOUT],0
    je .y
    lea r11,[rel RAIconP2]
.y:
    xor r8d,r8d
.x:
    mov eax,r8d
    shr eax,3
    lea r9,[rsi+rax]
    mov ecx,r8d
    not ecx
    and ecx,7
    xor eax,eax
    mov r10,[rbp+RA_PLANES]
    dec r10
    imul r10,[rbp+RA_STRIDE]
    add r9,r10                 ; highest plane to lowest
    mov r10,[rbp+RA_PLANES]
.bit:
    movzx edx,byte [r9]
    bt edx,ecx
    adc eax,eax
    sub r9,[rbp+RA_STRIDE]
    dec r10
    jnz .bit
    mov eax,[r11+rax*4]
    stosd
    inc r8d
    cmp r8,[rbp+RA_W]
    jb .x
    add rsi,[rbp+RA_ROWBYTES]
    inc qword [rbp+RA_Y]
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jb .y
    mov eax,1
.ret:
    ret
.fail:
    xor eax,eax
    ret
.unsupported:
    mov eax,4
    ret
align 4
RAIconP1: dd 0,0xffffffff,0xff000000,0xffff8800
RAIconP2: dd 0,0xff000000,0xffffffff,0xff3b67a2,0xff7b7b7b,0xffafafaf,0xffaa907c,0xffffa997

%include "amiga_glow.inc"
