; Circus CRXG compression 2, strict zlib, filters 0..3 fixed-length.
; Format facts GARbro ImageCRX.cs (MIT). Original NASM.
; 24/32-bit and 2..256 indexed RGB, no differential/overscan/external files.
; Compression 1/3 and row filter 4 deliberately refused.
DecodeVnCrxNative:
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
    mov dword [r12+INF_DETAIL],80+(16<<8)
    cmp rdx,26
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    cmp dword [rsi],'CRXG'
    jne .unsupported
    cmp word [rsi+12],2
    jne .unsupported
    ; only no-flags, or explicit compressed size flag; exact stream.
    movzx eax,word [rsi+14]
    test eax,0xffef
    jnz .unsupported
    mov [rbp-80],eax
    movzx eax,word [rsi+18]
    cmp eax,2
    ja .unsupported
    mov [rbp-100],eax
    movzx eax,word [rsi+16]
    mov [rbp-96],eax
    cmp eax,1
    jbe .direct
    cmp eax,256
    ja .unsupported
    mov dword [rbp-104],1
    lea ebx,[eax+eax*2+20]
    jmp .header
.direct:
    add eax,3
    mov [rbp-104],eax
    mov ebx,20
.header:
    cmp qword [rbp-64],rbx
    jbe .bad
    test dword [rbp-80],16
    jz .sizeok
    lea rax,[rbx+4]
    cmp rax,[rbp-64]
    ja .bad
    mov eax,[rsi+rbx]
    add ebx,4
    add rax,rbx
    cmp rax,[rbp-64]
    jne .bad
.sizeok:
    mov [rbp-112],rbx
    movzx r14d,word [rsi+8]
    movzx r15d,word [rsi+10]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov eax,r14d
    imul eax,[rbp-104]
    mov [rbp-116],eax           ; unpadded stride bytes
    cmp dword [rbp-104],1
    je .rawsize
    inc eax                     ; one filter byte each row
.rawsize:
    imul rax,r15
    mov [rbp-128],rax
    add rax,8192
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rcx,[rbp-72]
    add rcx,[rbp-112]
    mov rdx,[rbp-64]
    sub rdx,[rbp-112]
    mov r8,[r12+INF_WORKPTR]
    add r8,8192
    mov r9,[rbp-128]
    call VnZlib
    test eax,eax
    jz .bad
    mov rsi,[r12+INF_WORKPTR]
    add rsi,8192
    mov rdi,[r12+INF_OUTPTR]
    cmp dword [rbp-104],1
    je .indexed
    ; Decode directly in the decompressed buffer, byte predictors refer
    ; to a row with one byte prefix. No cross-row reads on first row.
    xor ebx,ebx
    mov r13d,[rbp-116]
.row:
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,3
    ja .unsupported
    mov r10d,eax
    test ebx,ebx
    jnz .rowaddr
    test eax,eax
    jnz .bad
.rowaddr:
    mov ecx,r13d
    xor edx,edx
    mov r8d,[rbp-104]
    cmp r10d,0
    je .left
    mov r9,rsi
    sub r9,r13
    dec r9
    cmp r10d,1
    je .up
    cmp r10d,2
    je .diagleft
    ; upper-right, final pixel literal
    lea r9,[r9+r8]
    sub ecx,r8d
    jz .converted
    jmp .addloop
.diagleft:
    sub r9,r8
    add edx,r8d
    jmp .addloop
.left:
    mov r9,rsi
    sub r9,r8
    add edx,r8d
    jmp .addloop
.up:
.addloop:
    cmp edx,ecx
    jae .converted
    mov al,[r9+rdx]
    add [rsi+rdx],al
    inc edx
    jmp .addloop
.converted:
    mov ecx,r14d
    cmp dword [rbp-104],4
    je .rgb32
.rgb24:
    movzx eax,word [rsi]
    movzx edx,byte [rsi+2]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rsi,3
    dec ecx
    jnz .rgb24
    jmp .rowdone
.rgb32:
    mov eax,[rsi]
    cmp dword [rbp-100],1
    je .store32
    ror eax,8                  ; ABGR -> BGRA
    cmp dword [rbp-100],2
    je .store32
    xor eax,0xff000000
.store32:
    stosd
    add rsi,4
    dec ecx
    jnz .rgb32
.rowdone:
    inc ebx
    cmp ebx,r15d
    jb .row
    jmp .ok
.indexed:
    mov rbx,[rbp-72]
    add rbx,20
    mov rcx,[rbp-88]
.idx:
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,[rbp-96]
    jae .bad
    lea rdx,[rax+rax*2]
    movzx eax,byte [rbx+rdx+2]
    movzx r8d,byte [rbx+rdx+1]
    shl r8d,8
    or eax,r8d
    movzx r8d,byte [rbx+rdx]
    shl r8d,16
    or eax,r8d
    ; reference convention: magenta sentinel shown white
    cmp eax,0xff00ff
    jne .palstore
    mov eax,0xffffff
.palstore:
    or eax,0xff000000
    stosd
    dec rcx
    jnz .idx
.ok:
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.unsupported:
    jmp DecodeVnNative.unsupported
