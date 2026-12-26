; Black Belt HAM-E hardware, non-interlaced ILBM four-plane hi-res.
; IRGB bits come from Amiga palette output, not raw bitplane index.
; Each two hi-res pixels encode one 8-bit data unit. Header scanline
; cookie + 64 RGB triplets; 1..4 initial palette rows.
RATryHamE:
    cmp qword [rbp+RA_CTX],1
    jne .absent
    cmp qword [rbp+RA_PLANES],4
    jne .absent
    cmp qword [rbp+RA_W],400
    jb .absent
    test qword [rbp+RA_W],1
    jnz .absent
    test qword [rbp+RA_CAMG],0x8000
    jz .absent
    cmp qword [rbp+RA_PALCNT],16
    jb .absent
    mov rcx,[rbp+RA_PALETTE]
    lea r11,[rbp+RA_SAVED4]  ; contiguous 16-byte map, unused during pixel convert
    xor r8d,r8d
.map:
    mov edx,[rcx+r8*4]
    mov eax,edx
    shr eax,20
    and eax,8
    mov r9d,edx
    shr r9d,13
    and r9d,4
    or eax,r9d
    mov r9d,edx
    shr r9d,6
    and r9d,2
    or eax,r9d
    shr edx,4
    and edx,1
    or eax,edx
    mov [r11+r8],al
    inc r8d
    cmp r8d,16
    jb .map
    mov rsi,[rbp+RA_INDICES]
    call .cookie
    test eax,eax
    jz .absent
    mov [rbp+RA_LAYOUT],rax
    cmp qword [rbp+RA_MASKING],0
    jne .unsupported
    cmp qword [rbp+RA_LINEPAL],0
    jne .unsupported
    test qword [rbp+RA_CAMG],0x880 ; native HAM/EHB excluded
    jnz .unsupported
    mov qword [rbp+RA_SCRATCH],0
    test qword [rbp+RA_CAMG],4
    jz .alloc
    test qword [rbp+RA_H],1
    jnz .unsupported
.alloc:
    sub rsp,1024 ; separate 256-entry palette for odd field, also for normal path (stable cleanup)
    mov [rbp+RA_SCRATCH],rsp
    mov rdi,rsp
    mov eax,0xff000000
    mov ecx,256
    rep stosd
    ; palette table is now scratch. Initial RGB entries all black.
    mov rdi,[rbp+RA_PALETTE]
    mov eax,0xff000000
    mov ecx,256
    rep stosd
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_OUTPTR]
    mov rsi,[rbp+RA_INDICES]
    mov qword [rbp+RA_Y],0
    mov qword [rbp+RA_PALCNT],0 ; number of loaded palette rows, even field
    mov qword [rbp+RA_PALSZ],0  ; odd field bank count
    mov qword [rbp+RA_FLAGS],0  ; data phase
.row:
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jae .done
    mov rsi,[rbp+RA_INDICES]
    imul rax,[rbp+RA_W]
    add rsi,rax
    call .cookie
    test eax,eax
    jz .data
    cmp rax,[rbp+RA_LAYOUT]
    jne .activeunsupported
    cmp qword [rbp+RA_FLAGS],0
    jne .activeunsupported
    test qword [rbp+RA_CAMG],4
    jz .evenpal
    test qword [rbp+RA_Y],1
    jz .evenpal
    mov r8,[rbp+RA_PALSZ]
    cmp r8,4
    jae .activeunsupported
    inc qword [rbp+RA_PALSZ]
    shl r8,8
    add r8,[rbp+RA_SCRATCH]
    jmp .load
.evenpal:
    mov r8,[rbp+RA_PALCNT]
    cmp r8,4
    jae .activeunsupported
    inc qword [rbp+RA_PALCNT]
    shl r8,8
    add r8,[rbp+RA_PALETTE]
.load:
    add rsi,16                    ; eight byte header => sixteen hi-res pixels
    mov ecx,64
.loadpal:
    call .value
    shl eax,16
    mov edx,eax
    call .value
    shl eax,8
    or edx,eax
    call .value
    or eax,edx
    or eax,0xff000000
    mov [r8],eax
    add r8,4
    dec ecx
    jnz .loadpal
    mov rcx,[rbp+RA_W]
    test qword [rbp+RA_CAMG],4
    jnz .black
    shr rcx,1
.black:
    mov eax,0xff000000
    rep stosd
    jmp .next
.data:
    cmp qword [rbp+RA_PALCNT],0
    je .activebad
    mov rax,[rbp+RA_PALETTE]
    mov [rbp+RA_VAL2],rax
    test qword [rbp+RA_CAMG],4
    jz .datamode
    mov rax,[rbp+RA_PALCNT]
    cmp rax,[rbp+RA_PALSZ]
    jne .activebad
    test qword [rbp+RA_Y],1
    jz .datamode
    mov rax,[rbp+RA_SCRATCH]
    mov [rbp+RA_VAL2],rax
.datamode:
    mov qword [rbp+RA_FLAGS],1
    mov rcx,[rbp+RA_W]
    shr rcx,1
    mov dword [rbp+RA_HOLD],0xff000000
    mov qword [rbp+RA_VAL],0      ; palette bank
.pixel:
    call .value
    cmp qword [rbp+RA_LAYOUT],0x14
    je .indexed
    cmp eax,0x40
    jb .register
    mov edx,eax
    and edx,63
    shl edx,2
    and eax,0xc0
    cmp eax,0x40
    je .blue
    cmp eax,0x80
    je .red
    ; green
    shl edx,8
    mov eax,[rbp+RA_HOLD]
    and eax,0xffff00ff
    or eax,edx
    jmp .hold
.blue:
    mov eax,[rbp+RA_HOLD]
    and eax,0xffffff00
    or eax,edx
    jmp .hold
.red:
    shl edx,16
    mov eax,[rbp+RA_HOLD]
    and eax,0xff00ffff
    or eax,edx
    jmp .hold
.register:
    cmp eax,60
    jb .banked
    sub eax,60
    mov [rbp+RA_VAL],rax
    mov eax,[rbp+RA_HOLD]
    jmp .store
.banked:
    mov rdx,[rbp+RA_VAL]
    shl rdx,6
    add eax,edx
.indexed:
    mov rdx,[rbp+RA_VAL2]
    mov eax,[rdx+rax*4]
.hold:
    mov [rbp+RA_HOLD],eax
.store:
    stosd
    test qword [rbp+RA_CAMG],4
    jz .single
    stosd
.single:
    dec rcx
    jnz .pixel
.next:
    inc qword [rbp+RA_Y]
    ; Charge each row to stop over-time on large (but valid-dimension) files.
    mov edx,[rbp+RA_W]
    call RACharge
    test eax,eax
    jz .activebad
    jmp .row
.done:
    cmp qword [rbp+RA_FLAGS],1
    jne .activebad
    mov rcx,[rbp+RA_INFO]
    mov eax,[rbp+RA_W]
    test qword [rbp+RA_CAMG],4
    jnz .widthok
    shr eax,1
.widthok:
    mov [rcx+INF_SRCW],eax
    mov [rcx+INF_OUTW],eax
    mov eax,1
.activeexit:
    add rsp,1024
    ret
.activebad:
    xor eax,eax
    jmp .activeexit
.activeunsupported:
    mov eax,4
    jmp .activeexit
.absent:
    mov eax,-1
    ret
.bad:
    xor eax,eax
    ret
.unsupported:
    mov eax,4
    ret

; Read a paired IRGB unit, preserve ecx, edx, r8, r11 etc.
.value:
    movzx eax,byte [rsi]
    movzx eax,byte [r11+rax]
    shl eax,4
    movzx r9d,byte [rsi+1]
    or al,[r11+r9]
    add rsi,2
    ret
.cookie:
    push rsi
    call .value
    cmp eax,0xa2
    jne .nocookie
    call .value
    cmp eax,0xf5
    jne .nocookie
    call .value
    cmp eax,0x84
    jne .nocookie
    call .value
    cmp eax,0xdc
    jne .nocookie
    call .value
    cmp eax,0x6d
    jne .nocookie
    call .value
    cmp eax,0xb0
    jne .nocookie
    call .value
    cmp eax,0x7f
    jne .nocookie
    call .value
    cmp eax,0x14
    je .cookieok
    cmp eax,0x18
    je .cookieok
.nocookie:
    xor eax,eax
.cookieok:
    pop rsi
    ret
