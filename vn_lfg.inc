; Leaf LEAFCODE 4-bit paired pixels, LZSS, row/column order, transparent key.
; Format facts: GARbro ImageLFG.cs (MIT); original NASM.
DecodeVnLfgNative:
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
    mov [rbp-72],rsi
    mov dword [r12+INF_DETAIL],80+(17<<8)
    cmp rdx,48
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    cmp dword [rsi],'LEAF'
    jne .unsupported
    cmp dword [rsi+4],'CODE'
    jne .unsupported
    movzx eax,byte [rsi+40]
    cmp eax,1
    ja .unsupported
    mov [rbp-80],eax
    movzx eax,byte [rsi+41]
    mov [rbp-96],eax
    movsx eax,word [rsi+32]
    movsx r14d,word [rsi+36]
    sub r14d,eax
    js .bad
    inc r14d
    shl r14d,3
    movsx eax,word [rsi+34]
    movsx r15d,word [rsi+38]
    sub r15d,eax
    js .bad
    inc r15d
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    shr rax,1
    cmp eax,[rsi+44]
    jne .bad
    mov [rbp-104],rax
    add rax,4096
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rsi,[rbp-72]
    mov r13,rsi
    add r13,[rbp-64]
    add rsi,48
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    xor eax,eax
    mov ecx,512
    rep stosq
    mov r11,rdi
    add r11,[rbp-104]
    mov r8d,0xfee
    xor r9d,r9d
    xor r14d,r14d
.flag:
    cmp rdi,r11
    je .finish
    test r14d,r14d
    jnz .bit
    cmp rsi,r13
    jae .bad
    movzx r9d,byte [rsi]
    inc rsi
    mov r14d,8
.bit:
    test r9d,0x80
    jz .match
    cmp rsi,r13
    jae .bad
    movzx eax,byte [rsi]
    inc rsi
    ; literal interleaves color bits: even positions -> low nibble,
    ; odd positions -> high nibble.
    mov edx,0x55
    pext r10d,eax,edx
    mov edx,0xaa
    pext eax,eax,edx
    shl eax,4
    or eax,r10d
    stosb
    mov [rbx+r8],al
    inc r8d
    and r8d,4095
    add r9d,r9d
    dec r14d
    jmp .flag
.match:
    lea rax,[rsi+2]
    cmp rax,r13
    ja .bad
    movzx eax,word [rsi]
    add rsi,2
    mov ecx,eax
    and ecx,15
    add ecx,3
    shr eax,4
    mov r10d,eax
    lea rax,[rdi+rcx]
    cmp rax,r11
    ja .bad
.copy:
    mov al,[rbx+r10]
    stosb
    mov [rbx+r8],al
    inc r8d
    and r8d,4095
    inc r10d
    and r10d,4095
    dec ecx
    jnz .copy
    add r9d,r9d
    dec r14d
    jmp .flag
.finish:
    cmp rsi,r13
    jne .bad
    ; Expand RGB nibble stream (three nibbles per color).
    mov rsi,[rbp-72]
    add rsi,8
    lea rdi,[rbp-192]
    xor ecx,ecx
.palette:
    mov edx,ecx
    lea edx,[edx+edx*2]
    mov eax,edx
    shr eax,1
    movzx r8d,byte [rsi+rax]
    test dl,1
    jnz .redlow
    shr r8d,4
    jmp .red
.redlow:
    and r8d,15
.red:
    imul r8d,17
    shl r8d,16
    inc edx
    mov eax,edx
    shr eax,1
    movzx r9d,byte [rsi+rax]
    test dl,1
    jnz .greenlow
    shr r9d,4
    jmp .green
.greenlow:
    and r9d,15
.green:
    imul r9d,17
    shl r9d,8
    or r8d,r9d
    inc edx
    mov eax,edx
    shr eax,1
    movzx eax,byte [rsi+rax]
    test dl,1
    jnz .bluelow
    shr eax,4
    jmp .blue
.bluelow:
    and eax,15
.blue:
    imul eax,17
    or eax,r8d
    cmp ecx,[rbp-96]
    je .alpha
    or eax,0xff000000
.alpha:
    stosd
    inc ecx
    cmp ecx,16
    jb .palette
    add rbx,4096
    mov r14d,[r12+INF_OUTW]
    mov rdi,[r12+INF_OUTPTR]
    xor r8d,r8d      ; y
.row:
    xor r9d,r9d      ; pair x
.pair:
    cmp dword [rbp-80],1
    jne .column
    mov eax,r14d
    shr eax,1
    imul eax,r8d
    add eax,r9d
    jmp .pixel
.column:
    mov eax,r9d
    imul eax,r15d
    add eax,r8d
.pixel:
    movzx edx,byte [rbx+rax]
    mov eax,edx
    shr eax,4
    mov eax,[rbp-192+rax*4]
    stosd
    and edx,15
    mov eax,[rbp-192+rdx*4]
    stosd
    inc r9d
    lea eax,[r9d*2]
    cmp eax,r14d
    jb .pair
    inc r8d
    cmp r8d,r15d
    jb .row
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
