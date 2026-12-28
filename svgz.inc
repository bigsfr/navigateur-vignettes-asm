; Single-member gzip/DEFLATE SVGZ, bound both payload and output to 2 MiB.
; Only FTEXT, FNAME and FCOMMENT optional flags supported. CRC32/ISIZE checked.
section .text
DecodeSvgzNative:
    lea r10,[DecodeSvgNative]
    jmp DecodeGzipVectorNative
DecodeGzipVectorNative:
    push rbp
    mov rbp,rsp
    sub rsp,160              ; dispatch pointer at rbp-96, disjoint from arg5/shadow
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-96],r10
    cmp rdx,20
    jb .fail
    cmp rdx,2097152
    ja .unsupported
    cmp word [rcx],0x8b1f
    jne .fail
    cmp byte [rcx+2],8
    jne .fail
    test byte [rcx+3],0xe6 ; reject FHCRC/FEXTRA/reserved flags
    jnz .unsupported
    lea r10,[rcx+rdx-8] ; trailer
    mov [rbp-40],r10
    mov eax,[r10+4] ; ISIZE, exact within bounded domain
    cmp eax,5
    jb .fail
    cmp eax,2097152
    ja .unsupported
    mov [rbp-48],rax
    add eax,63
    and eax,-64
    mov [rbp-56],rax
    lea r11,[rcx+10]
    test byte [rcx+3],8
    jz .comment
.name:
    cmp r11,r10
    jae .fail
    cmp byte [r11],0
    lea r11,[r11+1]
    jne .name
.comment:
    test byte [rcx+3],16
    jz .body
.findcomment:
    cmp r11,r10
    jae .fail
    cmp byte [r11],0
    lea r11,[r11+1]
    jne .findcomment
.body:
    mov rdx,r10
    sub rdx,r11
    cmp rdx,2
    jb .fail
    mov [rbp-64],r11
    mov [rbp-72],rdx
    mov rcx,[r9+INF_WORKPTR]
    mov [rbp-80],rcx
    mov rax,[r9+INF_WORKSIZE]
    mov [rbp-88],rax
    mov rdx,[rbp-56]
    add rdx,4096
    cmp rax,rdx
    jb .worksmall
    test rcx,rcx
    jz .worksmall
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-32]
    mov rdx,[rbp-48]
    add rdx,[rbp-72]
    shl rdx,5 ; explicit inflation + CRC charge
    call BudgetCharge
    test eax,eax
    jz .badbudget
    mov rax,[rbp-32]
    mov rcx,[rbp-80]
    add rcx,[rbp-56]
    mov [rax+INF_WORKPTR],rcx
    mov rcx,[rbp-88]
    sub rcx,[rbp-56]
    mov [rax+INF_WORKSIZE],rcx
    mov [rsp+32],rax
    mov rcx,[rbp-64]
    mov rdx,[rbp-72]
    mov r8,[rbp-80]
    mov r9,[rbp-48]
    call PspInflateStrictRaw
    mov r9,[rbp-32]
    mov rcx,[rbp-80]
    mov [r9+INF_WORKPTR],rcx
    mov rcx,[rbp-88]
    mov [r9+INF_WORKSIZE],rcx
    test eax,eax
    jnz .crcstart
    cmp byte [r9+INF_DETAIL],33
    je .badbudget
    jmp .fail
.crcstart:
    ; IEEE CRC32, not SSE4.2 CRC32C
    mov rcx,[rbp-80]
    mov rdx,[rbp-48]
    mov eax,-1
.crcbyte:
    movzx r8d,byte [rcx]
    xor eax,r8d
    mov r9d,8
.crcbit:
    mov r8d,eax
    and r8d,1
    neg r8d
    and r8d,0xedb88320
    shr eax,1
    xor eax,r8d
    dec r9d
    jnz .crcbit
    inc rcx
    dec rdx
    jnz .crcbyte
    not eax
    mov r10,[rbp-40]
    cmp eax,[r10]
    jne .fail
    mov r9,[rbp-32]
    mov rcx,[rbp-80]
    mov rdx,[rbp-48]
    mov r8,rcx
    add r8,[rbp-56]
    mov [r9+INF_WORKPTR],r8
    mov rax,[rbp-88]
    sub rax,[rbp-56]
    mov [r9+INF_WORKSIZE],rax
    mov r8,[rbp-24]
    call qword [rbp-96]
    mov r9,[rbp-32]
    mov rcx,[rbp-80]
    mov [r9+INF_WORKPTR],rcx
    mov rcx,[rbp-88]
    mov [r9+INF_WORKSIZE],rcx
    mov rcx,[rbp-56]
    add [r9+INF_WORKNEED],rcx
    leave
    ret
.worksmall:
    mov rax,[rbp-56]
    add rax,4096
    mov [r9+INF_WORKNEED],rax
    mov dword [r9+INF_DETAIL],17
    mov eax,3
    leave
    ret
.unsupported:
    mov eax,4
    leave
    ret
.fail:
    mov r9,[rbp-32]
    mov dword [r9+INF_DETAIL],19
.badbudget:
    xor eax,eax
    leave
    ret
