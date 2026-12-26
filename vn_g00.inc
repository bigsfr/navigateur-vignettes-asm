; RealLive G00 standalone types 0 (BGR24), 1 (indexed BGRA palette).
; Format facts: morkt GARbro ImageG00.cs (MIT), original NASM.
; Type 2 tile/composition deliberately unsupported. No external files.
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
    cmp eax,1
    ja .unsupported
    mov [rbp-72],eax
    cmp rdx,13
    jb .bad
    mov eax,[rsi+5]
    add rax,5
    cmp rax,rdx
    jne .bad
    movzx r14d,word [rsi+1]
    movzx r15d,word [rsi+3]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov eax,[rsi+9]
    mov [rbp-96],rax
    cmp dword [rbp-72],0
    jne .indexed
    mov rcx,[rbp-88]
    lea rcx,[rcx+rcx*2]
    cmp rax,rcx
    jne .bad
    mov dword [rbp-104],3
    mov dword [rbp-108],1
    jmp .alloc
.indexed:
    mov rcx,[rbp-88]
    add rcx,6                  ; 2-byte count and at least one BGRA entry
    cmp rax,rcx
    jb .bad
    add rcx,1020
    cmp rax,rcx
    ja .bad
    mov dword [rbp-104],1
    mov dword [rbp-108],2
.alloc:
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    lea r13,[rsi+13]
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
.ok:
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
