; DRS unencrypted standalone images. Header magic bytes are fixed format IDs.
; Layout reference: GARbro ImageDRG.cs (MIT); independently written.
; Never opens a companion file, reads a key or invokes a decryption path.
DecodeVnDrsPlain:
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
    mov dword [r12+INF_DETAIL],80+(23<<8)
    cmp rdx,9
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    mov eax,[rsi]
    mov ebx,3
    cmp eax,0xb3b3aab9          ; FULL variant
    je .head
    cmp eax,0xbaaaadab          ; TRUE variant
    je .head
    cmp eax,0xb7b8b6b7          ; HIGH variant
    jne .unsupported
    mov ebx,2
.head:
    mov [rbp-72],ebx
    movzx r14d,word [rsi+4]
    movzx r15d,word [rsi+6]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov eax,r14d
    imul eax,ebx
    mov ecx,eax
    add eax,3
    and eax,-4
    sub ecx,eax
    neg ecx
    mov [rbp-96],ecx            ; padding bytes per row
    imul rax,r15
    mov [rbp-104],rax
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov r13,rsi
    add r13,[rbp-64]
    add rsi,8
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    mov r14,rbx
    add r14,[rbp-104]
.packet:
    cmp rdi,r14
    je .unpack
    cmp rsi,r13
    jae .bad
    movzx r8d,byte [rsi]
    inc rsi
    cmp r8d,4
    ja .literal
    mov ecx,1
    cmp r8d,2
    ja .distance
    cmp rsi,r13
    jae .bad
    movzx ecx,byte [rsi]
    inc rsi
    test ecx,ecx
    jz .bad
.distance:
    mov eax,1
    test r8d,r8d
    jz .match
    cmp rsi,r13
    jae .bad
    movzx eax,byte [rsi]
    inc rsi
    test r8b,1
    jnz .match
    cmp rsi,r13
    jae .bad
    mov ah,[rsi]
    inc rsi
.match:
    test eax,eax
    jz .bad
    lea rax,[rax+rax*2]
    mov rdx,rdi
    sub rdx,rax
    cmp rdx,rbx
    jb .bad
    mov r10,rdx
    call .count
    mov rdx,r10
.mcopy:
    mov al,[rdx]
    stosb
    inc rdx
    dec ecx
    jnz .mcopy
    jmp .packet
.literal:
    lea ecx,[r8d-4]
    call .count
    lea rdx,[rsi+rcx]
    cmp rdx,r13
    ja .bad
    rep movsb
    jmp .packet
.count:
    lea ecx,[rcx+rcx*2]
    mov rdx,r14
    sub rdx,rdi
    cmp rcx,rdx
    cmova rcx,rdx
    ret
.unpack:
    cmp rsi,r13
    jne .bad
    mov rsi,rbx
    mov rdi,[r12+INF_OUTPTR]
    mov r15d,[r12+INF_OUTH]
.row:
    mov ecx,[r12+INF_OUTW]
    cmp dword [rbp-72],2
    je .rgb565
.bgr:
    movzx eax,byte [rsi+2]
    shl eax,16
    mov ax,[rsi]
    or eax,0xff000000
    stosd
    add rsi,3
    dec ecx
    jnz .bgr
    jmp .next
.rgb565:
    movzx edx,word [rsi]
    mov eax,edx
    and eax,31
    mov r8d,eax
    shl eax,3
    shr r8d,2
    or eax,r8d
    mov r8d,edx
    shr r8d,5
    and r8d,63
    mov r9d,r8d
    shl r8d,2
    shr r9d,4
    or r8d,r9d
    shl r8d,8
    or eax,r8d
    shr edx,11
    mov r8d,edx
    shl edx,3
    shr r8d,2
    or edx,r8d
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rsi,2
    dec ecx
    jnz .rgb565
.next:
    mov eax,[rbp-96]
    add rsi,rax
    dec r15d
    jnz .row
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.unsupported:
    jmp DecodeVnNative.unsupported
.done:
    jmp DecodeVnNative.done
