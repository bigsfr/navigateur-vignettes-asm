; Four autonomous raster formats. Pure memory Win64 ABI, no external I/O.
; RMCheck bounds + budget. All layouts exact; single image only.
RM_ENTRY DecodeFarbfeld78,32,'f'
    cmp qword [rbp+RM_LEN],16
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    mov rax,0x646c656662726166   ; "farbfeld"
    cmp qword [rcx],rax
    jne RMFail
    mov eax,[rcx+8]
    bswap eax
    mov [rbp+RM_W],rax
    mov eax,[rcx+12]
    bswap eax
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_DATAOFF],16
    mov qword [rbp+RM_STRIDE],8
    mov qword [rbp+RM_MODE],0
    jmp SimpleRaster78Body
RM_ENTRY DecodeAai78,33,'a'
    cmp qword [rbp+RM_LEN],8
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    mov eax,[rcx]
    mov [rbp+RM_W],rax
    mov eax,[rcx+4]
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_DATAOFF],8
    mov qword [rbp+RM_STRIDE],4
    mov qword [rbp+RM_MODE],1
    jmp SimpleRaster78Body
RM_ENTRY DecodeAvs78,34,'a'
    cmp qword [rbp+RM_LEN],8
    jb RMFail
    mov rcx,[rbp+RM_BUF]
    mov eax,[rcx]
    bswap eax
    mov [rbp+RM_W],rax
    mov eax,[rcx+4]
    bswap eax
    mov [rbp+RM_H],rax
    mov qword [rbp+RM_DATAOFF],8
    mov qword [rbp+RM_STRIDE],4
    mov qword [rbp+RM_MODE],2
    jmp SimpleRaster78Body
RM_ENTRY DecodeMtv78,35,'m'
    mov rcx,[rbp+RM_BUF]
    xor edx,edx
    call SimpleMtvNumber78
    jc RMFail
    mov [rbp+RM_W],rax
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],32
    jne RMFail
    inc rdx
    call SimpleMtvNumber78
    jc RMFail
    mov [rbp+RM_H],rax
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],10
    je .lineend
    cmp byte [rcx+rdx],13
    jne RMFail
    inc rdx
    cmp rdx,[rbp+RM_LEN]
    jae RMFail
    cmp byte [rcx+rdx],10
    jne RMFail
.lineend:
    inc rdx
    mov [rbp+RM_DATAOFF],rdx
    mov qword [rbp+RM_STRIDE],3
    mov qword [rbp+RM_MODE],3
    jmp SimpleRaster78Body
; Bounded unsigned dimension: rcx immutable source, rdx cursor.
; 1..5 digits, no spaces, no locale, value <=16384. CF=error.
SimpleMtvNumber78:
    xor eax,eax
    xor r8d,r8d
.next:
    cmp rdx,[rbp+RM_LEN]
    jae .end
    movzx r9d,byte [rcx+rdx]
    sub r9d,'0'
    cmp r9d,9
    ja .end
    inc r8d
    cmp r8d,5
    ja .bad
    imul eax,10
    add eax,r9d
    cmp eax,16384
    ja .bad
    inc rdx
    jmp .next
.end:
    test eax,eax
    jz .bad
    clc
    ret
.bad:
    stc
    ret
SimpleRaster78Body:
    mov rax,[rbp+RM_W]
    test rax,rax
    jz RMFail
    cmp rax,16384
    ja RMFail
    mov rdx,[rbp+RM_H]
    test rdx,rdx
    jz RMFail
    cmp rdx,16384
    ja RMFail
    imul rax,rdx
    cmp rax,16777216
    ja RMFail
    mov [rbp+RM_COUNT],rax
    imul rax,[rbp+RM_STRIDE]
    add rax,[rbp+RM_DATAOFF]
    cmp rax,[rbp+RM_LEN]
    jne RMFail
    call RMCheck
    cmp eax,1
    jne RMExit
    mov r8,[rbp+RM_BUF]
    add r8,[rbp+RM_DATAOFF]
    mov r9,[rbp+RM_OUTCUR]
    mov r10,[rbp+RM_COUNT]
.loop:
    cmp qword [rbp+RM_MODE],1
    je .aai
    cmp qword [rbp+RM_MODE],2
    je .avs
    cmp qword [rbp+RM_MODE],3
    je .mtv
    ; 16-bit BE samples -> floor(v/257), in BGRA little endian.
    ; For v=hi*256+lo, floor(v/257)=hi-(lo<hi).
    xor edx,edx
    movzx eax,byte [r8+4]
    cmp byte [r8+5],al
    sbb eax,0
    or edx,eax
    movzx eax,byte [r8+2]
    cmp byte [r8+3],al
    sbb eax,0
    shl eax,8
    or edx,eax
    movzx eax,byte [r8]
    cmp byte [r8+1],al
    sbb eax,0
    shl eax,16
    or edx,eax
    movzx eax,byte [r8+6]
    cmp byte [r8+7],al
    sbb eax,0
    shl eax,24
    or edx,eax
    jmp .store
.aai:
    mov edx,[r8]                ; BGRA
    cmp edx,0xfe000000          ; Dune opaque alpha 254 -> 255
    jb .store
    or edx,0xff000000
    jmp .store
.avs:
    mov edx,[r8]                ; ARGB byte order
    bswap edx
    jmp .store
.mtv:
    movzx edx,byte [r8+2]
    movzx eax,byte [r8+1]
    shl eax,8
    or edx,eax
    movzx eax,byte [r8]
    shl eax,16
    or edx,eax
    or edx,0xff000000
.store:
    mov [r9],edx
    add r9,4
    add r8,[rbp+RM_STRIDE]
    dec r10
    jnz .loop
    jmp RMOk
