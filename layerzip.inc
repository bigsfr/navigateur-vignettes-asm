; KRA/OpenRaster: ZIP central directory, strictly stored named PNG only.
; Full composite selected; no extraction / filenames opened externally.
; ABI same as PNG. Reject ZIP64/multi-disk/encrypted/descriptor entries.
DecodeLayerZipNative:
    push rbp
    mov rbp,rsp
    sub rsp,1120
    push rbx
    push rdi
    push rsi
    push r12
    push r13
    push r14
    push r15
    mov rbx,rcx
    mov r12,rdx
    mov r13,r9
    mov [rbp-8],r8
    test r9,r9
    jz .bad
    mov rcx,r9
    call BudgetInit
    mov dword [r13+INF_DETAIL],95
    cmp r12,22
    jb .bad
    cmp r12,2147483647
    ja .unsupported
    ; Search a proper EOCD with an exact final comment extent.
    lea rsi,[r12-22]
    mov rdi,rsi
    sub rdi,65535
    jns .search
    xor edi,edi
.search:
    cmp dword [rbx+rsi],0x06054b50
    jne .back
    movzx eax,word [rbx+rsi+20]
    lea rax,[rsi+rax+22]
    cmp rax,r12
    je .eocd
.back:
    cmp rsi,rdi
    jbe .bad
    dec rsi
    jmp .search
.eocd:
    cmp dword [rbx+rsi+4],0
    jne .unsupported
    movzx r14d,word [rbx+rsi+10]
    cmp word [rbx+rsi+8],r14w
    jne .bad
    test r14d,r14d
    jz .bad
    cmp r14d,65535
    je .unsupported
    mov r15d,[rbx+rsi+16]
    mov eax,[rbx+rsi+12]
    add rax,r15
    cmp rax,rsi
    jne .bad
    mov [rbp-16],rax
    mov [rbp-24],r15 ; start of central directory
    mov qword [rbp-32],0 ; selected PNG offset
    mov qword [rbp-40],0 ; mime entry present
    mov qword [rbp-48],0 ; selected data len
.loop:
    lea rax,[r15+46]
    cmp rax,[rbp-16]
    ja .bad
    lea rsi,[rbx+r15]
    cmp dword [rsi],0x02014b50
    jne .bad
    movzx eax,word [rsi+28]
    movzx edx,word [rsi+30]
    add edx,eax
    movzx ecx,word [rsi+32]
    add edx,ecx
    lea r15,[r15+rdx+46]
    cmp r15,[rbp-16]
    ja .bad
    cmp eax,15
    jne .mime
    cmp dword [rsi+46],'merg'
    jne .next
    cmp word [rsi+50],'ed'
    jne .next
    cmp dword [rsi+52],'imag'
    jne .next
    cmp dword [rsi+56],'e.pn'
    jne .next
    cmp byte [rsi+60],'g'
    jne .next
    cmp qword [rbp-32],0
    jne .bad
    call .stored
    jc .unsupported
    mov [rbp-32],rdi
    mov [rbp-48],r10
    mov eax,[rsi+16]
    mov [rbp-56],rax
    jmp .next
.mime:
    cmp eax,8
    jne .next
    mov rax,0x65707974656d696d ; "mimetype"
    cmp qword [rsi+46],rax
    jne .next
    cmp qword [rbp-40],0
    jne .bad
    call .stored
    jc .unsupported
    cmp r10,16
    je .checkora
    cmp r10,19
    jne .bad
    mov rax,0x69746163696c7070 ; deliberately compare strings bytewise later
    jmp .checkmime
.checkora:
.checkmime:
    lea rcx,[rel LayerMimeOra]
    cmp r10,16
    je .mimecmp
    lea rcx,[rel LayerMimeKra]
.mimecmp:
    xor eax,eax
.mimeloop:
    mov dl,[rbx+rdi]
    cmp dl,[rcx+rax]
    jne .bad
    inc rdi
    inc eax
    cmp rax,r10
    jb .mimeloop
    mov qword [rbp-40],1
.next:
    dec r14d
    jnz .loop
    cmp r15,[rbp-16]
    jne .bad
    cmp qword [rbp-40],1
    jne .bad
    cmp qword [rbp-32],0
    je .unsupported
    mov rdx,[rbp-48]
    cmp rdx,8
    jb .bad
    cmp rdx,67108864
    ja .unsupported
    shl rdx,1
    mov rcx,r13
    call BudgetCharge
    test eax,eax
    jz .bad
    ; CRC32 IEEE lookup table in stack; validate selected PNG payload.
    xor r8d,r8d
.tbl:
    mov eax,r8d
    mov ecx,8
.bit:
    shr eax,1
    jnc .skip
    xor eax,0xedb88320
.skip:
    dec ecx
    jnz .bit
    mov [rbp-1120+r8*4],eax
    inc r8d
    cmp r8d,256
    jb .tbl
    mov rsi,rbx
    add rsi,[rbp-32]
    mov rdx,[rbp-48]
    xor ecx,ecx
    mov eax,-1
.crc:
    movzx r8d,byte [rsi+rcx]
    xor r8d,eax
    and r8d,255
    shr eax,8
    xor eax,[rbp-1120+r8*4]
    inc rcx
    cmp rcx,rdx
    jb .crc
    not eax
    cmp eax,[rbp-56]
    jne .bad
    mov rcx,rsi
    mov r8,[rbp-8]
    mov r9,r13
    sub rsp,40
    call DecodePngNative
    add rsp,40
    jmp .ret
; Return rdi = data offset, r10 = length. Match central/local name, size,
; method, flags and CRC. Never allow payload overlapping central directory.
.stored:
    cmp word [rsi+8],0
    jne .stbad
    cmp word [rsi+10],0
    jne .stbad
    mov eax,[rsi+42]
    lea rdi,[rax+30]
    cmp rdi,[rbp-24]
    ja .stbad
    lea rdx,[rbx+rax]
    cmp dword [rdx],0x04034b50
    jne .stbad
    cmp dword [rdx+6],0
    jne .stbad
    mov eax,[rdx+14]
    cmp eax,[rsi+16]
    jne .stbad
    mov r10d,[rdx+22]
    cmp r10d,[rdx+18]
    jne .stbad
    cmp r10d,[rsi+20]
    jne .stbad
    cmp r10d,[rsi+24]
    jne .stbad
    movzx ecx,word [rdx+26]
    cmp cx,[rsi+28]
    jne .stbad
    movzx eax,word [rdx+28]
    add rdi,rcx
    add rdi,rax
    lea rax,[rdi+r10]
    cmp rax,[rbp-24]
    ja .stbad
    xor eax,eax
.namematch:
    cmp rax,rcx
    jae .stok
    mov r8b,[rdx+rax+30]
    cmp r8b,[rsi+rax+46]
    jne .stbad
    inc eax
    jmp .namematch
.stok:
    clc
    ret
.stbad:
    stc
    ret
.unsupported:
    mov eax,4
    jmp .ret
.bad:
    xor eax,eax
.ret:
    pop r15
    pop r14
    pop r13
    pop r12
    pop rsi
    pop rdi
    pop rbx
    leave
    ret
LayerMimeOra: db "image/openraster"
LayerMimeKra: db "application/x-krita"
