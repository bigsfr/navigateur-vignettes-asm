; RealLive G00 standalone types 0 (BGR24), 1 (indexed BGRA palette).
; Format facts: morkt GARbro ImageG00.cs (MIT), original NASM.
; Type 2: first populated region, one or more BGRA rectangles, transparent canvas.
DecodeVnG00Native:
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
    mov dword [r12+INF_DETAIL],80+(11<<8)
    cmp rdx,5
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    movzx eax,byte [rsi]
    cmp eax,2
    ja .unsupported
    mov [rbp-72],eax
    cmp rdx,13
    jb .bad
    mov qword [rbp-120],13
    cmp dword [rbp-72],2
    jne .normal
    cmp rdx,41
    jb .bad
    mov ecx,[rsi+5]
    test ecx,ecx
    jz .bad
    cmp ecx,4096
    ja .unsupported
    mov [rbp-136],ecx
    imul eax,ecx,24
    add eax,17
    cmp rax,rdx
    ja .bad
    mov [rbp-120],rax
    mov ecx,[rsi+rax-8]
    lea rax,[rax+rcx-8]
    jmp .checksize
.normal:
    mov eax,[rsi+5]
    add rax,5
 .checksize:
    cmp rax,rdx
    jne .bad
    movzx r14d,word [rsi+1]
    movzx r15d,word [rsi+3]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-120]
    mov eax,[rsi+rax-4]
    mov [rbp-96],rax
    cmp dword [rbp-72],2
    je .tiledsize
    cmp dword [rbp-72],0
    jne .indexed
    mov rcx,[rbp-88]
    lea rcx,[rcx+rcx*2]
    cmp rax,rcx
    jne .bad
    mov dword [rbp-104],3
    mov dword [rbp-108],1
    jmp .alloc
.tiledsize:
    cmp eax,224
    jb .bad
    cmp eax,67108864
    ja .unsupported
    jmp .bytes
.indexed:
    mov rcx,[rbp-88]
    add rcx,6                  ; 2-byte count and at least one BGRA entry
    cmp rax,rcx
    jb .bad
    add rcx,1020
    cmp rax,rcx
    ja .bad
.bytes:
    mov dword [rbp-104],1
    mov dword [rbp-108],2
.alloc:
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov r13,[rbp-120]
    add r13,rsi
    mov [rbp-128],rsi
    add rsi,[rbp-64]           ; exclusive input end
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    lea r14,[rbx]
    add r14,[rbp-96]           ; exclusive output end
    mov r15d,1
.packet:
    cmp rdi,r14
    je .finished
    cmp r15d,1
    jne .flag
    cmp r13,rsi
    jae .bad
    movzx r15d,byte [r13]
    inc r13
    or r15d,256
.flag:
    shr r15d,1
    jnc .match
    mov ecx,[rbp-104]
    lea rax,[r13+rcx]
    cmp rax,rsi
    ja .bad
    lea rax,[rdi+rcx]
    cmp rax,r14
    ja .bad
    mov al,[r13]
    mov [rdi],al
    inc r13
    inc rdi
    cmp ecx,1
    je .packet
    mov ax,[r13]
    mov [rdi],ax
    add r13,2
    add rdi,2
    jmp .packet
.match:
    lea rax,[r13+2]
    cmp rax,rsi
    ja .bad
    movzx eax,word [r13]
    add r13,2
    mov ecx,eax
    and ecx,15
    add ecx,[rbp-108]
    shr eax,4
    imul eax,[rbp-104]
    test eax,eax
    jz .bad
    imul ecx,[rbp-104]
    mov rdx,rdi
    sub rdx,rax
    cmp rdx,rbx
    jb .bad
    lea rax,[rdi+rcx]
    cmp rax,r14
    ja .bad
.copy:
    mov al,[rdx]
    inc rdx
    mov [rdi],al
    inc rdi
    dec ecx
    jnz .copy
    jmp .packet
.finished:
    cmp r13,rsi
    jne .bad
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
    cmp dword [rbp-72],2
    je .tiled
    cmp dword [rbp-72],0
    jne .palette
.rgb:
    movzx eax,word [rbx]
    movzx edx,byte [rbx+2]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rbx,3
    dec rcx
    jnz .rgb
    jmp .ok
.palette:
    movzx r8d,word [rbx]
    test r8d,r8d
    jz .bad
    cmp r8d,256
    ja .bad
    add rbx,2
    lea rdx,[rbx+r8*4]
    lea rax,[rdx+rcx]
    cmp rax,r14
    jne .bad
.pixels:
    movzx eax,byte [rdx]
    inc rdx
    cmp eax,r8d
    jae .bad
    mov eax,[rbx+rax*4]         ; semantic straight alpha
    stosd
    dec rcx
    jnz .pixels
    jmp .ok
.tiled:
    mov ecx,[rbp-136]
    cmp ecx,[rbx]
    jne .bad
    lea r10,[rcx*8+4]
    cmp r10,[rbp-96]
    ja .bad
    xor r8d,r8d
    xor r9d,r9d
    xor r11d,r11d
.region:
    mov edx,[rbx+r8*8+8]
    test edx,edx
    jz .skipregion
    mov eax,[rbx+r8*8+4]
    cmp rax,r10                 ; ordered nonoverlapping blocks only
    jne .unsupported
    cmp edx,116
    jb .bad
    add r10,rdx
    cmp r10,[rbp-96]
    ja .bad
    test r9,r9
    jnz .skipregion
    lea r9,[rbx+rax]
    lea r11,[rbx+r10]
    imul eax,r8d,24
    add [rbp-128],rax           ; remembered REGION's placement
.skipregion:
    inc r8d
    cmp r8d,ecx
    jb .region
    cmp r10,[rbp-96]
    jne .bad
    test r9,r9
    jz .bad
    mov r14,r11
    cmp word [r9],1
    jne .unsupported
    movzx r15d,word [r9+2]
    test r15d,r15d
    jz .bad
    mov rcx,[rbp-88]
    xor eax,eax
    rep stosd
    lea rsi,[r9+116]
.rect:
    lea rdx,[rsi+92]
    cmp rdx,r14
    ja .bad
    mov r10,[rbp-128]
    movzx eax,word [rsi]
    movsxd r8,dword [r10+9]
    add r8,rax
    movzx eax,word [rsi+2]
    movsxd r9,dword [r10+13]
    add r9,rax
    movzx r11d,word [rsi+6]
    test r11d,r11d
    jz .bad
    movzx ebx,word [rsi+8]
    test ebx,ebx
    jz .bad
    mov r10d,[r12+INF_SRCW]
    cmp r8,r10
    jae .bad
    lea rax,[r8+r11]
    cmp rax,r10
    ja .bad
    mov eax,[r12+INF_SRCH]
    cmp r9,rax
    jae .bad
    lea rcx,[r9+rbx]
    cmp rcx,rax
    ja .bad
    imul r9,r10
    add r9,r8
    mov rdi,[r12+INF_OUTPTR]
    lea rdi,[rdi+r9*4]
    mov rsi,rdx
    mov eax,ebx
    imul rax,r11
    lea rax,[rsi+rax*4]
    cmp rax,r14
    ja .bad
    sub r10,r11
    shl r10,2
.row:
    mov ecx,r11d
    rep movsd
    add rdi,r10
    dec ebx
    jnz .row
    dec r15d
    jnz .rect
    cmp rsi,r14
    jne .bad
.ok:
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
