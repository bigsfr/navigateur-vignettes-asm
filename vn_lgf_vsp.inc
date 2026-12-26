; Native standalone Leaf LGF and AliceSoft VSP, original NASM.
; LGF facts: GARbro ImageLGF.cs (MIT). VSP facts: haniwa.technology/tech/vsp.html
; and xsys35c/tools/vsp.c (reference only). No external resource.
; LGF .lgf exact dimensions/length, opaque BGR24/BGRX32 or RGBX palette.
DecodeVnLgfNative:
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
    mov dword [r12+INF_DETAIL],80+(13<<8)
    cmp rdx,12
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    mov eax,[rsi]
    and eax,0xffffff
    cmp eax,'lgf'
    jne .unsupported
    movzx eax,byte [rsi+3]
    cmp eax,9
    je .depthok
    cmp eax,24
    je .depthok
    cmp eax,32
    jne .unsupported
.depthok:
    mov [rbp-72],eax
    movzx r14d,word [rsi+4]
    movzx r15d,word [rsi+6]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    mov ecx,[rbp-72]
    lea rbx,[rsi+12]
    cmp ecx,9
    jne .direct
    add rax,1036
    cmp rax,[rbp-64]
    jne .bad
    jmp .prepared
.direct:
    shr ecx,3
    imul rax,rcx
    add rax,12
    cmp rax,[rbp-64]
    jne .bad
.prepared:
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
    cmp dword [rbp-72],9
    je .indexed
    cmp dword [rbp-72],32
    je .x32
.x24:
    movzx eax,word [rbx]
    movzx edx,byte [rbx+2]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rbx,3
    dec rcx
    jnz .x24
    jmp .ok
.x32:
    mov eax,[rbx]
    or eax,0xff000000
    stosd
    add rbx,4
    dec rcx
    jnz .x32
    jmp .ok
.indexed:
    lea rsi,[rbx+1024]
.idx:
    movzx eax,byte [rsi]
    inc rsi
    mov eax,[rbx+rax*4]
    bswap eax
    shr eax,8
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

; VSP no magic: route only .vsp. PC-98 max 80 columns of 8 pixels,
; height 401 as supported by reference converter; exact stream exhaustion.
; Full column planes buffer independent of earlier work; never read uninitialised
; data: horizontal references require a previous column, plane references
; require a completed earlier plane. Opaque stored palette, no external bank.
DecodeVnVspNative:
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
    mov dword [r12+INF_DETAIL],80+(14<<8)
    cmp rdx,58
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    movzx eax,word [rsi]
    cmp eax,80
    ja .bad
    movzx r14d,word [rsi+4]
    sub r14d,eax
    jbe .bad
    cmp r14d,80
    ja .bad
    mov [rbp-96],r14d           ; columns
    shl r14d,3
    movzx eax,word [rsi+2]
    cmp eax,400
    ja .bad
    movzx r15d,word [rsi+6]
    sub r15d,eax
    jbe .bad
    cmp r15d,401
    ja .bad
    cmp byte [rsi+9],15
    ja .bad
    ; palette BRG nibbles
    mov ecx,48
.palcheck:
    cmp byte [rsi+9+rcx],15
    ja .bad
    dec ecx
    jnz .palcheck
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    shr rax,1                  ; 4 plane bits per pixel
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rsi,[rbp-72]
    mov r13,rsi
    add r13,[rbp-64]
    add rsi,58
    mov rbx,[r12+INF_WORKPTR]
    mov rdi,rbx
    mov dword [rbp-104],0       ; column
    mov dword [rbp-108],0       ; plane
    mov dword [rbp-112],0       ; invert next cross-plane copy
.plane:
    lea r9,[rdi+r15]
.packet:
    cmp rdi,r9
    je .planeend
    cmp rsi,r13
    jae .bad
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,8
    jae .literal
    cmp eax,6
    je .invert
    cmp eax,7
    je .escaped
    cmp rsi,r13
    jae .bad
    movzx ecx,byte [rsi]
    inc rsi
    inc ecx
    cmp eax,2
    jne .length
    add ecx,ecx
.length:
    lea rdx,[rdi+rcx]
    cmp rdx,r9
    ja .bad
    test eax,eax
    jz .prev
    cmp eax,1
    je .repeat
    cmp eax,2
    je .pair
    ; cross-plane, same y. Prior plane must already be decoded.
    sub eax,3
    cmp eax,[rbp-108]
    jae .bad
    sub eax,[rbp-108]          ; negative plane difference
    movsxd rax,eax
    imul rax,r15
    lea rdx,[rdi+rax]
    mov r10b,[rbp-112]
.crossloop:
    mov al,[rdx]
    xor al,r10b
    stosb
    inc rdx
    dec ecx
    jnz .crossloop
    mov dword [rbp-112],0
    jmp .packet
.prev:
    cmp dword [rbp-104],0
    je .bad
    mov rdx,r15
    shl rdx,2
    neg rdx
    add rdx,rdi
.prevloop:
    mov al,[rdx]
    inc rdx
    stosb
    dec ecx
    jnz .prevloop
    jmp .packet
.repeat:
    cmp rsi,r13
    jae .bad
    lodsb
    rep stosb
    jmp .packet
.pair:
    lea rax,[rsi+2]
    cmp rax,r13
    ja .bad
    mov ax,[rsi]
    add rsi,2
    shr ecx,1
    rep stosw
    jmp .packet
.invert:
    mov dword [rbp-112],255
    jmp .packet
.escaped:
    cmp rsi,r13
    jae .bad
    lodsb
.literal:
    stosb
    jmp .packet
.planeend:
    inc dword [rbp-108]
    cmp dword [rbp-108],4
    jb .plane
    mov dword [rbp-108],0
    inc dword [rbp-104]
    mov eax,[rbp-104]
    cmp eax,[rbp-96]
    jb .plane
    cmp rsi,r13
    jne .bad
    ; Palette expansion once, stack local 16 BGRA entries.
    mov rsi,[rbp-72]
    add rsi,10
    lea rdi,[rbp-192]
    mov ecx,16
.pal:
    movzx eax,byte [rsi]        ; blue
    imul eax,17
    movzx edx,byte [rsi+2]      ; green
    imul edx,17
    shl edx,8
    or eax,edx
    movzx edx,byte [rsi+1]      ; red
    imul edx,17
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rsi,3
    dec ecx
    jnz .pal
    ; row-major BGRA, buffer source column-major plane order.
    mov rdi,[r12+INF_OUTPTR]
    xor r8d,r8d                 ; y
.row:
    lea rdx,[rbx+r8]
    mov ecx,[rbp-96]
.col:
    movzx r9d,byte [rdx]
    lea rax,[rdx+r15]
    movzx r10d,byte [rax]
    add rax,r15
    movzx r11d,byte [rax]
    add rax,r15
    movzx esi,byte [rax]
    mov r13d,8
.pixel:
    xor eax,eax
    shl esi,1
    ; shift bytes in 32-bit regs, extract bit 8
    bt esi,8
    adc eax,eax
    shl r11d,1
    bt r11d,8
    adc eax,eax
    shl r10d,1
    bt r10d,8
    adc eax,eax
    shl r9d,1
    bt r9d,8
    adc eax,eax
    mov eax,[rbp-192+rax*4]
    stosd
    dec r13d
    jnz .pixel
    lea rdx,[rdx+r15*4]
    dec ecx
    jnz .col
    inc r8d
    cmp r8d,r15d
    jb .row
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
