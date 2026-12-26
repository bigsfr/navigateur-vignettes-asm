; FORM DEEP: strict single-image, byte-component RGB, RGBA and opacity,
; arbitrary component order; no external state. Existing RA frame reused.
RADecodeDeep:
    mov rsi,[rbp+RA_BUF]
    mov eax,[rsi+4]
    bswap eax
    add rax,8
    cmp rax,[rbp+RA_LEN]
    ja .fail
    lea rdi,[rsi+rax]
    add rsi,12
.scan:
    inc qword [rbp+RA_BATCH]
    cmp qword [rbp+RA_BATCH],1024
    jb .within
    mov qword [rbp+RA_BATCH],0
    mov edx,8192
    call RACharge
    test eax,eax
    jz .fail
.within:
    cmp rsi,rdi
    je .ready
    mov rax,rdi
    sub rax,rsi
    cmp rax,8
    jb .fail
    mov eax,[rsi]
    mov ecx,[rsi+4]
    bswap ecx
    add rsi,8
    lea rdx,[rsi+rcx+1]
    sub rdx,1
    test cl,1
    jz .bounded
    inc rdx
.bounded:
    cmp rdx,rdi
    ja .fail
    cmp eax,'DGBL'
    je .dgbl
    cmp eax,'DPEL'
    je .dpel
    cmp eax,'DLOC'
    je .dloc
    cmp eax,'DBOD'
    je .dbod
    cmp eax,'TVDC'
    je .tvdc
    cmp eax,'DCHG'
    je .unsup
    jmp .advance
.dgbl:
    cmp qword [rbp+RA_BMHD],0
    jne .fail
    cmp ecx,8
    jne .fail
    mov [rbp+RA_BMHD],rsi
    movzx eax,word [rsi]
    rol ax,8
    mov [rbp+RA_W],rax
    movzx eax,word [rsi+2]
    rol ax,8
    mov [rbp+RA_H],rax
    movzx eax,word [rsi+4]
    rol ax,8
    cmp eax,5
    je .savecomp
    test eax,eax
    jnz .unsup
.savecomp:
    mov [rbp+RA_COMP],rax
    jmp .advance
.dpel:
    cmp qword [rbp+RA_PLANES],0
    jne .fail
    cmp ecx,16
    jb .fail
    mov eax,[rsi]
    bswap eax
    cmp eax,3
    jb .unsup
    cmp eax,4
    ja .unsup
    mov [rbp+RA_PLANES],rax
    lea eax,[rax*4+4]
    cmp ecx,eax
    jne .fail
    xor r8d,r8d
    xor r9d,r9d
.components:
    movzx eax,word [rsi+4+r8*4]
    rol ax,8
    cmp word [rsi+6+r8*4],0x0800
    jne .unsup
    cmp eax,11
    jne .normal
    mov eax,4
.normal:
    dec eax
    cmp eax,3
    ja .unsup
    bts r9d,eax
    jc .fail
    cmp eax,3
    je .mapped
    neg eax
    add eax,2
.mapped:
    mov [rbp+RA_SAVED1+r8],al
    inc r8d
    cmp r8,[rbp+RA_PLANES]
    jb .components
    and r9d,7
    cmp r9d,7
    jne .unsup
    jmp .advance
.dloc:
    cmp ecx,8
    jne .fail
    cmp qword [rbp+RA_LAYOUT],0
    jne .unsup
    mov [rbp+RA_LAYOUT],rsi
    jmp .advance
.tvdc:
    cmp ecx,32
    jne .fail
    cmp qword [rbp+RA_CMAP],0
    jne .fail
    mov [rbp+RA_CMAP],rsi
    jmp .advance
.dbod:
    cmp qword [rbp+RA_BODY],0
    jne .unsup
    mov [rbp+RA_BODY],rsi
    mov [rbp+RA_BODYSZ],rcx
.advance:
    mov rsi,rdx
    jmp .scan
.ready:
    cmp qword [rbp+RA_BODY],0
    je .fail
    cmp qword [rbp+RA_PLANES],0
    je .fail
    mov rax,[rbp+RA_W]
    imul rax,[rbp+RA_H]
    test rax,rax
    jz .fail
    cmp rax,67108864
    ja .fail
    mov [rbp+RA_TOTALPX],rax
    mov rcx,[rbp+RA_LAYOUT]
    test rcx,rcx
    jz .dimsok
    movzx edx,word [rcx]
    rol dx,8
    cmp rdx,[rbp+RA_W]
    jne .unsup
    movzx edx,word [rcx+2]
    rol dx,8
    cmp rdx,[rbp+RA_H]
    jne .unsup
    cmp dword [rcx+4],0
    jne .unsup
.dimsok:
    cmp qword [rbp+RA_COMP],5
    jne .rawsize
    cmp qword [rbp+RA_CMAP],0
    je .fail
    jmp .caps
.rawsize:
    imul rax,[rbp+RA_PLANES]
    mov rcx,[rbp+RA_BODYSZ]
    sub rcx,rax
    jb .fail
    cmp rcx,7
    ja .fail
.caps:
    call RACheck
    cmp eax,1
    jne .ret
    mov rdx,[rbp+RA_TOTALPX]
    shl rdx,2
    call RACharge
    test eax,eax
    jz .fail
    mov rdi,[rbp+RA_INFO]
    mov rdi,[rdi+INF_OUTPTR]
    mov rsi,[rbp+RA_BODY]
    mov rax,[rbp+RA_TOTALPX]
    cmp qword [rbp+RA_COMP],5
    je .tvdecode
.rawpx:
    mov dword [rdi],0xff000000
    xor ecx,ecx
.chan:
    movzx r8d,byte [rbp+RA_SAVED1+rcx]
    mov dl,[rsi+rcx]
    mov [rdi+r8],dl
    inc ecx
    cmp rcx,[rbp+RA_PLANES]
    jb .chan
    add rsi,rcx
    add rdi,4
    dec rax
    jnz .rawpx
    jmp .success
.tvdecode:
    mov [rbp+RA_ROWPOS],rdi
    mov rcx,rax
    mov eax,0xff000000
    rep stosd
    mov rax,[rbp+RA_BODYSZ]
    add rax,rsi
    mov [rbp+RA_DATAEND],rax
    mov r11,[rbp+RA_CMAP]
.tvrow:
    mov qword [rbp+RA_COL],0
.tvchannel:
    mov rcx,[rbp+RA_COL]
    movzx edi,byte [rbp+RA_SAVED1+rcx]
    add rdi,[rbp+RA_ROWPOS]
    mov r8,[rbp+RA_W]
    xor r9d,r9d                 ; current sample
    xor r10d,r10d               ; low nibble pending?
.tvnext:
    call .nibble
    jc .fail
    movzx eax,word [r11+rax*2]
    rol ax,8
    mov ecx,1
    test ax,ax
    jnz .delta
    call .nibble
    jc .fail
    lea ecx,[eax+1]
    jmp .emit
.delta:
    add r9b,al
.emit:
    cmp rcx,r8
    ja .fail
    sub r8,rcx
.run:
    mov [rdi],r9b
    add rdi,4
    dec ecx
    jnz .run
    test r8,r8
    jnz .tvnext
    inc qword [rbp+RA_COL]
    mov rcx,[rbp+RA_COL]
    cmp rcx,[rbp+RA_PLANES]
    jb .tvchannel
    mov rax,[rbp+RA_W]
    shl rax,2
    add [rbp+RA_ROWPOS],rax
    inc qword [rbp+RA_Y]
    mov rax,[rbp+RA_Y]
    cmp rax,[rbp+RA_H]
    jb .tvrow
    mov rax,[rbp+RA_DATAEND]
    sub rax,rsi
    cmp rax,7
    ja .fail
.success:
    mov eax,1
.ret:
    ret
.nibble:
    test r10d,r10d
    jnz .low
    cmp rsi,[rbp+RA_DATAEND]
    jae .eof
    movzx eax,byte [rsi]
    inc rsi
    mov edx,eax
    and edx,15
    shr eax,4
    mov r10d,1
    clc
    ret
.low:
    mov eax,edx
    xor r10d,r10d
    ret
.eof:
    stc
    ret
.unsup:
    mov eax,4
    ret
.fail:
    xor eax,eax
    ret
