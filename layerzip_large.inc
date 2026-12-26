; Selective ZIP32 for large ORA/KRA. Caller owns one read-only handle.
; No unpack, layer reads, archive-sized allocation or external filenames.
; Limits: 64MiB< archive <=2GiB-1, CD <=1MiB, 1024 entries,
; filename <=1024, no extras/descriptors, local records contiguous in
; central order, selected stored PNG <=8MiB. Reject ZIP64/multi-disk.
; Return rax=PNG, rdx=length or zero. FileBufEnsure owns buffer.
LayerZipLarge:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx          ; entry
    mov [rbp-16],rdx         ; handle
    mov [rbp-24],r8          ; archive length
    cmp r8,67108864
    jbe .bad
    cmp r8,2147483647
    ja .bad
    cmp r8,[rcx+E_SIZE]
    jne .bad
    call GetTickCount64
    add rax,5000
    mov [rbp-200],rax
    ; Bind opened file to scan identity, before and after read.
    call .identity
    test eax,eax
    jz .bad
    mov rcx,[rbp-8]
    lea rdx,[LayerExtOra]
    call IsExtIn
    test eax,eax
    jz .kra
    lea rax,[LayerMimeOra]
    mov edx,16
    jmp .mimeexpected
.kra:
    mov rcx,[rbp-8]
    lea rdx,[LayerExtKra]
    call IsExtIn
    test eax,eax
    jz .bad
    lea rax,[LayerMimeKra]
    mov edx,19
.mimeexpected:
    mov [rbp-32],rax
    mov [rbp-40],rdx
    mov rcx,[rbp-8]
    mov edx,10485760
    call FileBufEnsure
    test rax,rax
    jz .bad
    mov [rbp-48],rax         ; CD and initial tail
    lea rax,[rax+1048576]
    mov [rbp-56],rax         ; local hdr+name scratch
    lea rax,[rax+1048576]
    mov [rbp-64],rax         ; PNG
    ; Typical archive has no comment: read only its final 22 bytes.
    ; Fall back to the bounded max EOCD+comment window if necessary.
    mov rdx,[rbp-24]
    sub rdx,22
    mov [rbp-208],rdx
    mov r8,[rbp-48]
    mov r9d,22
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp-48]
    cmp dword [rcx],0x06054b50
    jne .tail
    cmp word [rcx+20],0
    jne .tail
    xor edx,edx
    jmp .eocd
.tail:
    mov rdx,[rbp-24]
    sub rdx,65557
    mov [rbp-208],rdx
    mov r8,[rbp-48]
    mov r9d,65557
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp-48]
    mov edx,65535
.search:
    cmp dword [rcx+rdx],0x06054b50
    jne .back
    movzx eax,word [rcx+rdx+20]
    add eax,edx
    cmp eax,65535
    je .eocd
.back:
    dec edx
    jns .search
    jmp .bad
.eocd:
    add rcx,rdx
    cmp dword [rcx+4],0
    jne .bad
    movzx eax,word [rcx+10]
    test eax,eax
    jz .bad
    cmp eax,1024
    ja .bad
    cmp ax,[rcx+8]
    jne .bad
    mov [rbp-72],rax         ; entries remaining
    mov eax,[rcx+12]
    test eax,eax
    jz .bad
    cmp eax,1048576
    ja .bad
    mov [rbp-80],rax         ; CD bytes
    mov eax,[rcx+16]
    mov [rbp-88],rax         ; CD start absolute
    add rax,[rbp-80]
    mov rcx,[rbp-208]
    add rcx,rdx
    cmp rax,rcx
    jne .bad
    mov rdx,[rbp-88]
    mov r8,[rbp-48]
    mov r9,[rbp-80]
    call .read
    test eax,eax
    jz .bad
    mov qword [rbp-96],0     ; CD cursor
    mov qword [rbp-104],0    ; expected next local offset
    mov qword [rbp-112],0    ; MIME seen
    mov qword [rbp-120],0    ; PNG length; zero not seen
.loop:
    call .stillcurrent
    test eax,eax
    jz .bad
    mov rax,[rbp-96]
    lea rdx,[rax+46]
    cmp rdx,[rbp-80]
    ja .bad
    add rax,[rbp-48]
    mov [rbp-128],rax        ; CD record pointer
    cmp dword [rax],0x02014b50
    jne .bad
    cmp word [rax+6],20      ; version needed <=2.0
    ja .bad
    movzx ecx,word [rax+8]
    test ecx,~0x0800         ; only UTF-8 allowed, no descriptor/encryption
    jnz .bad
    cmp word [rax+10],0
    je .methodok
    cmp word [rax+10],8
    jne .bad
.methodok:
    cmp word [rax+30],0      ; no extra fields (including ZIP64)
    jne .bad
    cmp word [rax+34],0      ; disk start
    jne .bad
    ; UNIX type must be regular/directory/unspecified, no links/devices.
    ; Also reject a Windows reparse-point attribute in external attributes.
    test word [rax+38],0x0400
    jnz .bad
    movzx edx,word [rax+40]
    and edx,0xf000
    jz .typeok
    cmp edx,0x8000
    je .typeok
    cmp edx,0x4000
    jne .bad
.typeok:
    movzx ecx,word [rax+28]
    test ecx,ecx
    jz .bad
    cmp ecx,1024
    ja .bad
    mov [rbp-136],rcx        ; name len
    movzx r8d,word [rax+32]  ; comment
    mov rdx,[rbp-96]
    lea rdx,[rdx+rcx+46]
    add rdx,r8
    cmp rdx,[rbp-80]
    ja .bad
    mov [rbp-96],rdx
    mov edx,[rax+42]
    cmp rdx,[rbp-104]        ; exact local order/contiguity
    jne .bad
    mov r9,[rbp-136]
    add r9,30
    lea r8,[rdx+r9]
    cmp r8,[rbp-88]
    ja .bad
    mov [rbp-144],r8         ; local payload start
    mov ecx,[rax+20]
    cmp ecx,-1
    je .bad
    cmp dword [rax+24],-1
    je .bad
    add r8,rcx
    cmp r8,[rbp-88]
    ja .bad
    mov [rbp-104],r8
    mov r8,[rbp-56]
    call .read
    test eax,eax
    jz .bad
    mov rdx,[rbp-56]
    mov rax,[rbp-128]
    cmp dword [rdx],0x04034b50
    jne .bad
    mov cx,[rdx+4]
    cmp cx,[rax+6]
    jne .bad
    mov ecx,[rdx+6]
    cmp ecx,[rax+8]
    jne .bad
    mov ecx,[rdx+14]
    cmp ecx,[rax+16]
    jne .bad
    mov ecx,[rdx+18]
    cmp ecx,[rax+20]
    jne .bad
    mov ecx,[rdx+22]
    cmp ecx,[rax+24]
    jne .bad
    mov cx,[rdx+26]
    cmp cx,[rax+28]
    jne .bad
    cmp word [rdx+28],0
    jne .bad
    cmp word [rax+10],0
    jne .compare
    mov ecx,[rax+20]
    cmp ecx,[rax+24]
    jne .bad
.compare:
    xor ecx,ecx
.names:
    mov r8b,[rdx+rcx+30]
    test r8b,r8b             ; avoid ambiguous embedded NUL
    jz .bad
    cmp r8b,[rax+rcx+46]
    jne .bad
    inc ecx
    cmp rcx,[rbp-136]
    jb .names
    cmp ecx,8
    jne .previewname
    mov r8,0x65707974656d696d
    cmp [rax+46],r8
    jne .next
    test word [rax+40],0x4000
    jnz .bad
    test byte [rax+38],0x10
    jnz .bad
    cmp qword [rbp-112],0
    jne .bad
    cmp word [rax+10],0
    jne .bad
    mov ecx,[rax+20]
    cmp rcx,[rbp-40]
    jne .bad
    mov rdx,[rbp-144]
    mov r8,[rbp-56]
    mov r9,rcx
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp-56]
    mov rdx,[rbp-40]
    call .crc
    mov rdx,[rbp-128]
    cmp eax,[rdx+16]
    jne .bad
    mov rdx,[rbp-32]
    mov rcx,[rbp-56]
    xor eax,eax
.mimecmp:
    mov r8b,[rcx+rax]
    cmp r8b,[rdx+rax]
    jne .bad
    inc eax
    cmp rax,[rbp-40]
    jb .mimecmp
    mov qword [rbp-112],1
    jmp .next
.previewname:
    cmp ecx,15
    jne .next
    cmp dword [rax+46],'merg'
    jne .next
    cmp word [rax+50],'ed'
    jne .next
    cmp dword [rax+52],'imag'
    jne .next
    cmp dword [rax+56],'e.pn'
    jne .next
    cmp byte [rax+60],'g'
    jne .next
    test word [rax+40],0x4000
    jnz .bad
    test byte [rax+38],0x10
    jnz .bad
    cmp qword [rbp-120],0
    jne .bad
    cmp word [rax+10],0
    jne .bad
    mov ecx,[rax+20]
    cmp ecx,33
    jb .bad
    cmp ecx,8388608
    ja .bad
    mov [rbp-120],rcx
    mov rdx,[rbp-144]
    mov [rbp-152],rdx        ; defer payload read until every record valid
    mov eax,[rax+16]
    mov [rbp-160],eax
.next:
    dec qword [rbp-72]
    jnz .loop
    mov rax,[rbp-96]
    cmp rax,[rbp-80]
    jne .bad
    mov rax,[rbp-104]
    cmp rax,[rbp-88]
    jne .bad
    cmp qword [rbp-112],1
    jne .bad
    cmp qword [rbp-120],0
    je .bad
    call .stillcurrent
    test eax,eax
    jz .bad
    mov rdx,[rbp-152]
    mov r8,[rbp-64]
    mov r9,[rbp-120]
    call .read
    test eax,eax
    jz .bad
    mov rcx,[rbp-64]
    mov rax,0x0a1a0a0d474e5089
    cmp [rcx],rax
    jne .bad
    cmp dword [rcx+8],0x0d000000
    jne .bad
    cmp dword [rcx+12],'IHDR'
    jne .bad
    mov eax,[rcx+16]
    bswap eax
    test eax,eax
    jz .bad
    cmp eax,8192
    ja .bad
    mov edx,[rcx+20]
    bswap edx
    test edx,edx
    jz .bad
    cmp edx,8192
    ja .bad
    imul rax,rdx
    cmp rax,16777216        ; 16MP max for preview, decoder has own budgets
    ja .bad
    mov rdx,[rbp-120]
    call .crc
    cmp eax,[rbp-160]
    jne .bad
    call .identity
    test eax,eax
    jz .bad
    call .stillcurrent
    test eax,eax
    jz .bad
    mov rax,[rbp-64]
    mov rdx,[rbp-120]
    leave
    ret
.bad:
    xor eax,eax
    xor edx,edx
    leave
    ret

; Private helpers share rbp. Ensure Windows stack alignment/shadow area.
; Between synchronous reads, stop obsolete generation/zoom jobs and bound
; metadata traversal time. This does not claim to interrupt blocked OS I/O.
.stillcurrent:
    sub rsp,40
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .currentout
    call GetTickCount64
    cmp rax,[rbp-200]
    setb al
    movzx eax,al
.currentout:
    add rsp,40
    ret

.identity:
    sub rsp,40
    mov rcx,[rbp-16]
    lea rdx,[rbp-176]
    call GetFileSizeEx
    test eax,eax
    jz .identityout
    mov rax,[rbp-176]
    cmp rax,[rbp-24]
    jne .identitybad
    mov rcx,[rbp-16]
    xor edx,edx
    xor r8d,r8d
    lea r9,[rbp-184]
    call GetFileTime
    test eax,eax
    jz .identityout
    mov rcx,[rbp-8]
    mov rax,[rbp-184]
    cmp rax,[rcx+24]         ; same scanned FILETIME used in cache identity
    jne .identitybad
    mov eax,1
    jmp .identityout
.identitybad:
    xor eax,eax
.identityout:
    add rsp,40
    ret

; rdx=absolute offset,r8=destination,r9=length. exact read only.
.read:
    sub rsp,56
    mov [rsp+40],r8
    mov [rsp+48],r9
    test r9,r9
    jz .readbad
    cmp rdx,[rbp-24]
    ja .readbad
    mov rax,[rbp-24]
    sub rax,rdx
    cmp r9,rax
    ja .readbad
    mov rcx,[rbp-16]
    xor r8d,r8d
    xor r9d,r9d
    call SetFilePointerEx
    test eax,eax
    jz .readbad
    mov rcx,[rbp-16]
    mov rdx,[rsp+40]
    mov r8,[rsp+48]
    lea r9,[rbp-192]
    mov dword [rbp-192],0
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .readbad
    mov eax,[rbp-192]
    cmp rax,[rsp+48]
    jne .readbad
    mov eax,1
    jmp .readout
.readbad:
    xor eax,eax
.readout:
    add rsp,56
    ret

; IEEE reflected CRC32, not SSE4.2 CRC32C. Static table.
.crc:
    mov eax,-1
    lea r10,[LayerZipCrcTable]
    xor r8d,r8d
.crcloop:
    movzx r9d,byte [rcx+r8]
    xor r9b,al
    shr eax,8
    xor eax,[r10+r9*4]
    inc r8
    cmp r8,rdx
    jb .crcloop
    not eax
    ret

LayerExtOra: db "ora",0,0
LayerExtKra: db "kra",0,0
align 4
LayerZipCrcTable:
%assign lzc_i 0
%rep 256
    %assign lzc_v lzc_i
    %rep 8
        %if lzc_v & 1
            %assign lzc_v ((lzc_v >> 1) ^ 0xedb88320)
        %else
            %assign lzc_v (lzc_v >> 1)
        %endif
    %endrep
    dd lzc_v
    %assign lzc_i lzc_i+1
%endrep
