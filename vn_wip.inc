; Will Co WIPF first frame of planar BGR24 or indexed RGBX.
; Format facts: GARbro ImageWIP.cs (morkt, MIT). Original NASM.
; No neighboring .msk reads, no frame selection or multi-frame composition.
DecodeVnWipNative:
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
    mov dword [r12+INF_DETAIL],80+(12<<8)
    cmp rdx,32
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    cmp dword [rsi],'WIPF'
    jne .unsupported
    movzx ecx,word [rsi+4]
    test ecx,ecx
    jz .bad
    cmp ecx,4096
    ja .unsupported
    movzx eax,word [rsi+6]
    cmp eax,24
    je .depthok
    cmp eax,8
    jne .unsupported
.depthok:
    mov [rbp-72],eax
    ; Validate directory and payload boundaries before decoding frame zero.
    imul eax,ecx,24
    add eax,8
    cmp rax,[rbp-64]
    ja .bad
    mov [rbp-120],rax           ; offset of first palette or bitstream
    lea r10,[rsi+8]
    xor r11d,r11d
.frame:
    cmp dword [r10],0
    je .bad
    cmp dword [r10+4],0
    je .bad
    mov edx,[r10+20]
    test edx,edx
    jz .bad
    cmp dword [rbp-72],8
    jne .no_palette
    add rax,1024
.no_palette:
    add rax,rdx
    cmp rax,[rbp-64]
    ja .bad
    test r11d,r11d
    jnz .next
    mov [rbp-128],rax           ; end of frame zero (exclusive)
.next:
    inc r11d
    add r10,24
    dec ecx
    jnz .frame
    cmp rax,[rbp-64]
    jne .bad
    mov r14d,[rsi+8]
    mov r15d,[rsi+12]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-120]
    mov rcx,[rbp-88]
    cmp dword [rbp-72],8
    jne .planar
    add eax,1024
    jmp .layout
.planar:
    lea rcx,[rcx+rcx*2]
.layout:
    mov [rbp-96],rcx
    lea r13,[rsi+rax]
    mov [rbp-104],rsi
    lea rax,[rcx+4096]
    mov [rbp-112],r13
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rsi,[rbp-104]
    add rsi,[rbp-128]
    mov r13,[rbp-112]
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    xor eax,eax
    mov ecx,512
    rep stosq
    mov r14,rdi
    add r14,[rbp-96]
    mov r15d,1                  ; ring cursor
    mov r9d,1
.packet:
    cmp rdi,r14
    je .finish
    cmp r9d,1
    jne .bit
    cmp r13,rsi
    jae .bad
    movzx r9d,byte [r13]
    or r9d,256
    inc r13
.bit:
    shr r9d,1
    jnc .match
    cmp r13,rsi
    jae .bad
    mov al,[r13]
    inc r13
    mov [rdi],al
    inc rdi
    mov [rbx+r15],al
    inc r15d
    and r15d,4095
    jmp .packet
.match:
    lea rax,[r13+2]
    cmp rax,rsi
    ja .bad
    movzx edx,word [r13]
    add r13,2
    rol dx,8
    mov ecx,edx
    and ecx,15
    add ecx,2
    shr edx,4
    lea rax,[rdi+rcx]
    cmp rax,r14
    ja .bad
.loop:
    mov al,[rbx+rdx]
    mov [rdi],al
    inc rdi
    mov [rbx+r15],al
    inc r15d
    and r15d,4095
    inc edx
    and edx,4095
    dec ecx
    jnz .loop
    jmp .packet
.finish:
    cmp r13,rsi
    jne .bad
    lea rsi,[rbx+4096]
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
    cmp dword [rbp-72],8
    je .indexed
    lea rdx,[rsi+rcx]
    lea r8,[rdx+rcx]
.rgb:
    movzx eax,byte [r8]
    shl eax,16
    mov ah,[rdx]
    mov al,[rsi]
    or eax,0xff000000
    stosd
    inc rsi
    inc rdx
    inc r8
    dec rcx
    jnz .rgb
    jmp .ok
.indexed:
    mov rbx,[rbp-104]
    add rbx,[rbp-120]
.pal:
    movzx eax,byte [rsi]
    inc rsi
    mov eax,[rbx+rax*4]         ; R,G,B,reserved
    bswap eax
    shr eax,8
    or eax,0xff000000
    stosd
    dec rcx
    jnz .pal
.ok:
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
