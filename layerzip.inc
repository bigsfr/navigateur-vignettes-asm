; KRA/OpenRaster: ZIP central directory, named PNG STORED or DEFLATE (small archives).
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
    mov qword [rbp-80],0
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
    mov qword [rbp-48],0 ; selected uncompressed data len
    mov qword [rbp-80],0 ; original work pointer if partitioned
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
    call .record
    jc .unsupported
    mov [rbp-32],rdi
    mov [rbp-48],r10
    mov [rbp-64],r11 ; compressed length
    movzx eax,word [rsi+10]
    mov [rbp-72],rax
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
    cmp word [rsi+10],0 ; mimetype must remain stored
    jne .unsupported
    call .record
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
    ; Deflate member requires distinct bounded prefix in work; the PNG
    ; decoder gets only the suffix, never overwriting its input.
    mov rsi,rbx
    add rsi,[rbp-32]
    cmp qword [rbp-72],8
    jne .crcinit
    cmp qword [rbp-48],16777216 ; max unpacked PNG 16 MiB
    ja .unsupported
    cmp qword [rbp-64],16777216 ; max compressed PNG 16 MiB
    ja .unsupported
    mov rdx,[rbp-64]
    mov rcx,r13
    call BudgetCharge
    test eax,eax
    jz .bad
    mov rax,[rbp-48]
    add rax,63
    and rax,-64
    mov [rbp-96],rax
    add rax,4096
    cmp rax,[r13+INF_WORKSIZE]
    jbe .defwork
    mov [r13+INF_WORKNEED],rax
    mov byte [r13+INF_DETAIL],17
    mov eax,3
    jmp .ret
.defwork:
    mov r8,[r13+INF_WORKPTR]
    test r8,r8
    jz .bad
    mov [rbp-80],r8
    mov rax,[r13+INF_WORKSIZE]
    mov [rbp-88],rax
    sub rax,[rbp-96]
    mov [r13+INF_WORKSIZE],rax
    lea rax,[r8]
    add rax,[rbp-96]
    mov [r13+INF_WORKPTR],rax
    mov rcx,rsi
    mov rdx,[rbp-64]
    mov r9,[rbp-48]
    sub rsp,40
    mov [rsp+32],r13
    call PspInflateStrictRawCapped
    add rsp,40
    test eax,eax
    jz .bad
    mov rsi,[rbp-80]
.crcinit:
    ; CRC32 IEEE of decompressed PNG, independent of method.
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
    cmp qword [rbp-80],0
    je .ret
    cmp eax,3
    jne .ret
    mov rcx,[rbp-96]
    add [r13+INF_WORKNEED],rcx ; exact total work on retry
    jmp .ret
; Return rdi=data offset, r10=unpacked len, r11=compressed len. Match names, sizes,
; method, flags and CRC. Never allow payload overlapping central directory.
.record:
    cmp word [rsi+8],0
    jne .stbad
    cmp word [rsi+10],0
    je .methodok
    cmp word [rsi+10],8
    jne .stbad
.methodok:
    mov eax,[rsi+42]
    lea rdi,[rax+30]
    cmp rdi,[rbp-24]
    ja .stbad
    lea rdx,[rbx+rax]
    cmp dword [rdx],0x04034b50
    jne .stbad
    cmp word [rdx+6],0
    jne .stbad
    mov ax,[rdx+8]
    cmp ax,[rsi+10]
    jne .stbad
    mov eax,[rdx+14]
    cmp eax,[rsi+16]
    jne .stbad
    mov r10d,[rdx+22]
    mov r11d,[rdx+18]
    cmp r11d,[rsi+20]
    jne .stbad
    cmp r10d,[rsi+24]
    jne .stbad
    cmp word [rsi+10],0
    jne .recordsize
    cmp r10,r11
    jne .stbad
.recordsize:
    test r11,r11
    jz .stbad
    movzx ecx,word [rdx+26]
    cmp cx,[rsi+28]
    jne .stbad
    movzx eax,word [rdx+28]
    add rdi,rcx
    add rdi,rax
    lea rax,[rdi+r11]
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
    cmp qword [rbp-80],0
    je .unwind
    mov rcx,[rbp-80]
    mov [r13+INF_WORKPTR],rcx
    mov rcx,[rbp-88]
    mov [r13+INF_WORKSIZE],rcx
.unwind:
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
