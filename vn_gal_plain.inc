; LiveMaker/GraphicsGale Gale100..107. One visible full-canvas BGR24
; layer, optional independent alpha plane. Never accept shuffled storage.
; Layout reference: GARbro ImageGAL.cs (MIT); original assembly.
DecodeVnGalPlain:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rbx
    mov [rbp-16],rsi
    mov [rbp-24],rdi
    mov [rbp-32],r12
    mov [rbp-40],r13
    mov [rbp-48],r14
    mov [rbp-56],r15
    mov r12,r9
    mov rsi,rcx
    mov [rbp-64],rdx
    mov dword [r12+INF_DETAIL],80+(24<<8)
    cmp rdx,20
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    lea r13,[rsi+rdx]
    cmp dword [rsi],'Gale'
    jne .unsupported
    cmp word [rsi+4],'10'
    jne .unsupported
    movzx eax,byte [rsi+6]
    sub eax,'0'
    cmp eax,7
    ja .unsupported
    mov [rbp-72],eax
    mov dword [rbp-76],1       ; plain, no compression
    lea rbx,[rsi+16]
    cmp eax,2
    jbe .frame
    mov ecx,[rsi+7]
    cmp ecx,40
    jb .bad
    cmp ecx,256
    ja .unsupported
    lea rbx,[rsi+rcx+11]
    cmp rbx,r13
    ja .bad
    add eax,100
    cmp eax,[rsi+11]
    jne .bad
    cmp dword [rsi+27],1
    jne .unsupported
    cmp byte [rsi+32],0
    jne .unsupported            ; protection flag: never decode
    movzx eax,byte [rsi+33]
    cmp eax,1
    ja .unsupported
    mov [rbp-76],eax
    cmp dword [rsi+39],0
    jg .unsupported
    cmp dword [rsi+43],0
    jg .unsupported
.frame:
    lea rdx,[rbx+4]
    cmp rdx,r13
    ja .bad
    mov eax,[rbx]
    add rdx,rax
    lea rbx,[rdx+29]
    cmp rbx,r13
    ja .bad
    cmp dword [rdx+13],1
    jne .unsupported
    mov r14d,[rdx+17]
    mov r15d,[rdx+21]
    cmp dword [rdx+25],24
    jne .unsupported
    cmp dword [rbp-72],2
    jbe .geom
    cmp r14d,[rsi+15]
    jne .bad
    cmp r15d,[rsi+19]
    jne .bad
    cmp dword [rsi+23],24
    jne .bad
.geom:
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    lea rax,[rbx+22]
    cmp rax,r13
    ja .bad
    cmp qword [rbx],0
    jne .unsupported
    cmp byte [rbx+8],0
    je .unsupported
    cmp dword [rbx+9],-1
    jne .unsupported
    cmp dword [rbx+13],255
    jne .unsupported
    movzx ecx,byte [rbx+17]
    cmp ecx,1
    ja .unsupported
    mov [rbp-80],ecx
    mov ecx,[rbx+18]
    add rax,rcx
    cmp dword [rbp-72],7
    jne .skiplock
    inc rax
.skiplock:
    lea rbx,[rax+4]
    cmp rbx,r13
    ja .bad
    mov ecx,[rax]
    mov [rbp-96],rcx            ; stored pixel length
    mov [rbp-104],rbx           ; pixels
    add rbx,rcx
    lea rdx,[rbx+4]
    cmp rdx,r13
    ja .bad
    mov ecx,[rbx]
    mov [rbp-112],rcx
    mov [rbp-120],rdx
    add rdx,rcx
    cmp rdx,r13
    jne .bad
    test ecx,ecx
    setnz dl
    cmp dl,[rbp-80]
    jne .unsupported
    lea eax,[r14d+r14d*2+3]
    and eax,-4
    mov [rbp-128],eax
    imul rax,r15
    mov [rbp-136],rax
    lea eax,[r14d+3]
    and eax,-4
    mov [rbp-144],eax
    imul rax,r15
    mov [rbp-152],rax
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    cmp dword [rbp-76],0
    je .zlib
    mov rax,[rbp-96]
    cmp rax,[rbp-136]
    jne .bad
    cmp dword [rbp-80],0
    je .render
    mov rax,[rbp-112]
    cmp rax,[rbp-152]
    jne .bad
    jmp .render
.zlib:
    mov rax,[rbp-136]
    add rax,8192
    cmp dword [rbp-80],0
    je .alloc
    add rax,[rbp-152]
.alloc:
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    mov rcx,[rbp-104]
    mov rdx,[rbp-96]
    mov r8,[r12+INF_WORKPTR]
    add r8,8192
    mov [rbp-104],r8
    mov r9,[rbp-136]
    call VnZlib
    test eax,eax
    jz .bad
    cmp dword [rbp-80],0
    je .render
    mov rcx,[rbp-120]
    mov rdx,[rbp-112]
    mov r8,[rbp-104]
    add r8,[rbp-136]
    mov [rbp-120],r8
    mov r9,[rbp-152]
    call VnZlib
    test eax,eax
    jz .bad
.render:
    mov rdi,[r12+INF_OUTPTR]
    mov rsi,[rbp-104]
    mov rdx,[rbp-120]
    mov r15d,[r12+INF_OUTH]
.row:
    mov r8,rsi
    mov r9,rdx
    mov ecx,[r12+INF_OUTW]
.pixel:
    movzx eax,byte [r8+2]
    mov r10d,255
    cmp dword [rbp-80],0
    je .opaque
    movzx r10d,byte [r9]
    inc r9
.opaque:
    shl r10d,24
    shl eax,16
    mov ax,[r8]
    or eax,r10d
    stosd
    add r8,3
    dec ecx
    jnz .pixel
    mov eax,[rbp-128]
    add rsi,rax
    mov eax,[rbp-144]
    add rdx,rax
    dec r15d
    jnz .row
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.unsupported:
    jmp DecodeVnNative.unsupported
.done:
    jmp DecodeVnNative.done
