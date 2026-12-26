; NewIcons, normal IM1 ToolTypes image. No external file access.
; Called only after structurally validating the full DiskObject metadata.
; Palette and pixel lines independently padded and flushed.
; -1 no NewIcon; 0 corrupt; 4 unsupported; ABI as parent RA decoder.
RANewIcon:
    mov rsi,[rbp+RA_INFOPOS]
    mov r11,[rbp+RA_UNIT]
    mov qword [rbp+RA_SAVED1],0 ; first IM1
.find:
    test r11,r11
    jz .absent
    mov eax,[rsi]
    bswap eax
    cmp eax,10
    jb .skip
    cmp dword [rsi+4],'IM1='
    je .first
.skip:
    lea rsi,[rsi+rax+4]
    dec r11
    jmp .find
.first:
    cmp eax,128              ; length includes NUL, <=127 printable bytes
    ja .unsupported
    mov [rbp+RA_SAVED1],rsi
    mov [rbp+RA_SAVED2],r11
    movzx edx,byte [rsi+8]
    cmp edx,'B'
    je .transparent
    cmp edx,'C'
    jne .bad
    xor edx,edx
    jmp .setmask
.transparent:
    mov edx,1
.setmask:
    mov [rbp+RA_MASKING],rdx
    mov qword [rbp+RA_TRANS],0
    movzx eax,byte [rsi+9]
    sub eax,0x21
    cmp eax,1
    jb .bad
    cmp eax,93
    ja .bad
    mov [rbp+RA_W],rax
    movzx eax,byte [rsi+10]
    sub eax,0x21
    cmp eax,1
    jb .bad
    cmp eax,93
    ja .bad
    mov [rbp+RA_H],rax
    imul rax,[rbp+RA_W]
    mov [rbp+RA_TOTALPX],rax
    movzx eax,byte [rsi+11]
    sub eax,0x21
    cmp eax,4
    ja .unsupported
    movzx edx,byte [rsi+12]
    sub edx,0x21
    cmp edx,63
    ja .bad
    shl eax,6
    add eax,edx
    cmp eax,1
    jb .bad
    cmp eax,256
    ja .unsupported
    mov [rbp+RA_PALCNT],rax
    mov ecx,1
    mov edx,2
.depth:
    cmp edx,eax
    jae .depthok
    shl edx,1
    inc ecx
    jmp .depth
.depthok:
    mov [rbp+RA_PLANES],rcx
    lea rax,[rax+rax*2]
    mov [rbp+RA_PALSZ],rax
    add rax,[rbp+RA_TOTALPX]
    mov [rbp+RA_WORK],rax
    call RACheck
    cmp eax,1
    jne .ret
    ; palette at work[0] then index raster
    mov rax,[rbp+RA_INFO]
    mov rdi,[rax+INF_WORKPTR]
    mov [rbp+RA_PALETTE],rdi
    mov rsi,[rbp+RA_SAVED1]
    mov eax,[rsi]
    bswap eax
    lea r11,[rsi+rax+3] ; points to NUL, exclusive end
    add rsi,13           ; first character of palette
    mov r8,[rbp+RA_PALSZ]
    mov qword [rbp+RA_DATABITS],8
    lea rax,[r11+1]
    mov [rbp+RA_SAVED3],rax
    call RANewIconLine
    test eax,eax
    jz .bad
    mov [rbp+RA_COUNT],r8
    mov rsi,[rbp+RA_SAVED3]
    dec qword [rbp+RA_SAVED2]
    ; The palette can continue on additional IM1 lines, each line
    ; discards incomplete 7-bit transport padding. Pixel data begins
    ; on the first IM1 line *after* the palette is complete.
.palline:
    cmp qword [rbp+RA_COUNT],0
    je .palComplete
    cmp qword [rbp+RA_SAVED2],0
    je .bad
    mov eax,[rsi]
    bswap eax
    cmp eax,6
    jb .skipPalLine
    cmp dword [rsi+4],'IM1='
    jne .skipPalLine
    cmp eax,128
    ja .bad
    lea r11,[rsi+rax+3]
    lea rdx,[r11+1]
    mov [rbp+RA_SAVED3],rdx
    add rsi,8
    mov r8,[rbp+RA_COUNT]
    call RANewIconLine
    test eax,eax
    jz .bad
    mov [rbp+RA_COUNT],r8
    mov rsi,[rbp+RA_SAVED3]
    jmp .palNext
.skipPalLine:
    lea rsi,[rsi+rax+4]
.palNext:
    dec qword [rbp+RA_SAVED2]
    jmp .palline
.palComplete:
    mov [rbp+RA_INDICES],rdi
    mov rax,[rbp+RA_TOTALPX]
    mov [rbp+RA_COUNT],rax
    mov rax,[rbp+RA_PLANES]
    mov [rbp+RA_DATABITS],rax
.pixline:
    cmp qword [rbp+RA_COUNT],0
    je .done
    cmp qword [rbp+RA_SAVED2],0
    je .bad
    mov eax,[rsi]
    bswap eax
    cmp eax,6
    jb .skipPixLine
    cmp dword [rsi+4],'IM1='
    jne .skipPixLine
    cmp eax,128
    ja .bad
    lea r11,[rsi+rax+3]
    lea rdx,[r11+1]
    mov [rbp+RA_SAVED3],rdx
    add rsi,8
    mov r8,[rbp+RA_COUNT]
    call RANewIconLine
    test eax,eax
    jz .bad
    cmp rax,2
    je .bad
    mov [rbp+RA_COUNT],r8
    mov rsi,[rbp+RA_SAVED3]
    jmp .next
.skipPixLine:
    lea rsi,[rsi+rax+4]
.next:
    dec qword [rbp+RA_SAVED2]
    jmp .pixline
.done:
    ; palette validation and image output use only exactly expected indices
    mov rcx,[rbp+RA_INFO]
    mov rdi,[rcx+INF_OUTPTR]
    mov rsi,[rbp+RA_INDICES]
    mov r11,[rbp+RA_PALETTE]
    mov r10,[rbp+RA_TOTALPX]
.pixel:
    movzx ecx,byte [rsi]
    inc rsi
    cmp rcx,[rbp+RA_PALCNT]
    jae .bad
    cmp qword [rbp+RA_MASKING],0
    je .opaque
    test ecx,ecx
    jz .transparentPx
.opaque:
    lea rcx,[rcx+rcx*2]
    movzx eax,byte [r11+rcx]
    shl eax,8
    mov al,[r11+rcx+1]
    shl eax,8
    mov al,[r11+rcx+2]
    or eax,0xff000000
    jmp .put
.transparentPx:
    xor eax,eax
.put:
    stosd
    dec r10
    jnz .pixel
    mov eax,1
.ret:
    ret
.absent:
    mov eax,-1
    ret
.unsupported:
    mov eax,4
    ret
.bad:
    xor eax,eax
    ret

; Read one independently padded NewIcons text line.
; rsi=start r11=end (NUL excluded), rdi=output cursor,
; r8=max remaining cells, RA_DATABITS=width, returns r8 updated.
; A line ends at source boundary: leftover <=6 padding bits are discarded.
; If the final output limit is reached, extra full groups are rejected.
RANewIconLine:
    xor r9d,r9d     ; partial bit buffer
    xor r10d,r10d   ; count of partial bits
.nextchar:
    cmp rsi,r11
    je .end
    movzx eax,byte [rsi]
    inc rsi
    cmp eax,0x20
    jb .bad
    cmp eax,0x6f
    jbe .low
    cmp eax,0xa1
    jb .bad
    cmp eax,0xd0
    jbe .high
    sub eax,0xd0
    mov [rbp+RA_TMP],rax
    xor eax,eax
.zrun:
    call .feed
    jc .bad
    dec qword [rbp+RA_TMP]
    jnz .zrun
    jmp .nextchar
.low:
    sub eax,0x20
    jmp .one
.high:
    sub eax,0x51
.one:
    call .feed
    jc .bad
    jmp .nextchar
.end:
    cmp r10d,6
    ja .bad
    mov ecx,r10d
    mov edx,1
    shl edx,cl
    dec edx
    test r9d,edx
    jnz .bad
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret
.feed:
    shl r9d,7
    or r9d,eax
    add r10d,7
.consume:
    cmp r10d,[rbp+RA_DATABITS]
    jb .ok
    test r8,r8
    jz .padding
    sub r10d,[rbp+RA_DATABITS]
    mov ecx,r10d
    mov eax,r9d
    shr eax,cl
    mov ecx,[rbp+RA_DATABITS]
    mov edx,1
    shl edx,cl
    dec edx
    and eax,edx
    stosb
    dec r8
    jmp .consume
.padding:
    ; Only final partial transport group, at most six zero pad bits.
    cmp rsi,r11
    jne .feedbad
    cmp r10d,6
    ja .feedbad
    mov ecx,r10d
    mov edx,1
    shl edx,cl
    dec edx
    test r9d,edx
    jnz .feedbad
    xor r10d,r10d
.ok:
    xor eax,eax
    clc
    ret
.feedbad:
    stc
    ret
