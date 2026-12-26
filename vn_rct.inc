; Majiro standalone clear RCT TC00 / TC01 with empty base name.
; Format facts: GARbro ImageRCT.cs (MIT); original NASM.
; No encrypted, overlay, mask or neighboring-resource processing.
DecodeVnRctNative:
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
    mov dword [r12+INF_DETAIL],80+(15<<8)
    cmp rdx,20
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    cmp dword [rsi],0x9a925a98
    jne .unsupported
    mov eax,[rsi+4]
    mov ebx,20
    cmp eax,'TC00'
    je .header
    cmp eax,'TC01'
    jne .unsupported
    cmp rdx,22
    jb .bad
    cmp word [rsi+20],0
    jne .unsupported
    mov ebx,22
.header:
    mov eax,[rsi+16]
    add rax,rbx
    cmp rax,[rbp-64]
    jne .bad
    mov r14d,[rsi+8]
    mov r15d,[rsi+12]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    lea rax,[rax+rax*2]
    mov [rbp-96],rax
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov r13,rsi
    add r13,[rbp-64]
    add rsi,rbx
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    mov r15,rbx
    add r15,[rbp-96]
    mov ecx,1                  ; first literal pixel has implicit count
    jmp .literals
.next:
    cmp rdi,r15
    je .finish
    cmp rsi,r13
    jae .bad
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,128
    jae .reference
    mov ecx,eax
    inc ecx
    cmp eax,127
    jne .literals
    lea rax,[rsi+2]
    cmp rax,r13
    ja .bad
    movzx eax,word [rsi]
    add rsi,2
    add ecx,eax
.literals:
    lea rcx,[rcx+rcx*2]
    lea rax,[rsi+rcx]
    cmp rax,r13
    ja .bad
    lea rax,[rdi+rcx]
    cmp rax,r15
    ja .bad
    rep movsb
    jmp .next
.reference:
    mov ecx,eax
    and ecx,3
    inc ecx
    shr eax,2
    and eax,31
    mov r10d,eax
    cmp ecx,4
    jne .distance
    lea rax,[rsi+2]
    cmp rax,r13
    ja .bad
    movzx eax,word [rsi]
    add rsi,2
    add ecx,eax
.distance:
    ; Offsets in pixel units: signed horizontal delta and unsigned rows.
    lea rax,[RctOffsets]
    movsx edx,byte [rax+r10]
    mov r8d,edx
    and r8d,15
    sar edx,4
    imul r8d,r14d
    sub edx,r8d
    jns .bad
    imul edx,3
    movsxd rdx,edx
    add rdx,rdi
    cmp rdx,rbx
    jb .bad
    lea rcx,[rcx+rcx*2]
    lea rax,[rdi+rcx]
    cmp rax,r15
    ja .bad
.copy:
    mov al,[rdx]
    inc rdx
    stosb
    dec rcx
    jnz .copy
    jmp .next
.finish:
    cmp rsi,r13
    jne .bad
    mov rcx,[rbp-88]
    mov rdi,[r12+INF_OUTPTR]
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
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
; Offset encoding from documented codec table (format data, not code).
RctOffsets: db -16,-32,-48,-64,-80,-96,49,33,17,1,-15,-31,-47,50,34,18,2,-14,-30,-46,51,35,19,3,-13,-29,-45,36,20,4,-12,-28
