; Natural order mapping, from spectral frequency rank to coefficient index.
; Win64 rcx=block dimension X (8x8 units), rdx=block dimension Y,
; r8=uint32 output, r9=elements capacity. Supported power of two 1..32.
; JPEG XL stores rectangular frequency planes with smaller dimension
; as rows, larger dimension as columns. Return 1 or 0.
section .text
JxlVNaturalOrder:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov r12,r8
    test r12,r12
    jz .bad
    mov eax,ecx
    or eax,edx
    test ecx,ecx
    jz .bad
    test edx,edx
    jz .bad
    cmp ecx,32
    ja .bad
    cmp edx,32
    ja .bad
    lea eax,[rcx-1]
    test eax,ecx
    jnz .bad
    lea eax,[rdx-1]
    test eax,edx
    jnz .bad
    mov r13d,ecx
    mov r14d,edx
    cmp r13d,r14d
    jae .dims
    xchg r13d,r14d
.dims:
    mov r15d,r13d
    imul r15d,r14d             ; initial LLF size
    mov eax,r15d
    shl eax,6
    cmp r9,rax
    jb .bad
    mov ebx,r13d
    shl ebx,3                  ; larger pixel dimension
    mov ebp,r14d
    shl ebp,3                  ; smaller pixel dimension
    mov eax,r13d
    xor edx,edx
    div r14d
    mov r10d,eax
    dec r10d                   ; ratio-1
    bsf r11d,eax               ; log2 ratio
    xor esi,esi                ; diagonal index
.diag:
    xor edi,edi
    mov eax,esi
    sub eax,ebx
    inc eax
    cmovns edi,eax             ; min x
    mov ecx,ebx
    dec ecx
    cmp ecx,esi
    cmova ecx,esi              ; max x
    mov r9d,ecx
    mov r8d,edi
    test esi,1
    jz .ltr
    xchg edi,r9d
    mov r8d,-1
    jmp .point
.ltr:
    mov r8d,1
.point:
    mov edx,esi
    sub edx,edi
    test edx,r10d
    jnz .next
    mov ecx,r11d
    shr edx,cl
    cmp edx,ebp
    jae .bad
    mov eax,edx
    imul eax,ebx
    add eax,edi
    cmp edi,r13d
    jae .ac
    cmp edx,r14d
    jae .ac
    imul edx,r13d
    add edx,edi
    mov [r12+rdx*4],eax
    jmp .next
.ac:
    mov [r12+r15*4],eax
    inc r15d
.next:
    cmp edi,r9d
    je .diag_next
    add edi,r8d
    jmp .point
.diag_next:
    inc esi
    lea eax,[rbx*2-1]
    cmp esi,eax
    jb .diag
    mov eax,ebx
    imul eax,ebp
    cmp r15d,eax
    jne .bad
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret

; Apply Lehmer sequence onto natural order and scatter scan coefficients.
; Win64 rcx descriptor: natural u32*, Lehmer u32* (null for identity),
; scan i32*, dest i32*, scratch u32*, count u32, scratch capacity u32.
; All regions caller-supplied disjoint. Adaptive permutations bounded
; at 4096 positions in this prototype; identity supports 65536.
; Returns 1 or 0; discard dest on failure.
JxlVScatterOrder:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    mov rbx,rcx
    test rbx,rbx
    jz .bad
    mov r12,[rbx]
    mov r13,[rbx+8]
    mov r14,[rbx+16]
    mov r15,[rbx+24]
    mov r10d,[rbx+40]
    test r10d,r10d
    jz .bad
    cmp r10d,65536
    ja .bad
    test r12,r12
    jz .bad
    test r14,r14
    jz .bad
    test r15,r15
    jz .bad
    xor r11d,r11d
    test r13,r13
    jz .identity
    cmp r10d,4096
    ja .bad
    cmp r10d,[rbx+44]
    ja .bad
    mov rdx,[rbx+32]
    test rdx,rdx
    jz .bad
    mov eax,r10d
    xor ecx,ecx
.init:
    mov [rdx+rcx*4],ecx
    inc ecx
    cmp ecx,r10d
    jb .init
.adapt:
    mov ecx,[r13+r11*4]
    cmp ecx,eax
    jae .bad
    mov r8d,[rdx+rcx*4]       ; select available rank
    cmp r8d,r10d
    jae .bad
    mov r8d,[r12+r8*4]
    cmp r8d,r10d
    jae .bad
    mov r9d,[r14+r11*4]
    mov [r15+r8*4],r9d
    lea rdi,[rdx+rcx*4]
    lea rsi,[rdi+4]
    dec eax
    neg ecx
    add ecx,eax
    rep movsd
    inc r11d
    cmp r11d,r10d
    jb .adapt
    jmp .ok
.identity:
    mov eax,[r12+r11*4]
    cmp eax,r10d
    jae .bad
    mov ecx,[r14+r11*4]
    mov [r15+rax*4],ecx
    inc r11d
    cmp r11d,r10d
    jb .identity
.ok:
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
