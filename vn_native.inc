; Native standalone visual novel images: AliceSoft QNT (v0-2), PMS (v1-2).
; Format facts from GARbro (morkt, MIT), ImageQNT.cs / ImagePMS.cs.
; Original NASM implementation. Win64 memory ABI, straight BGRA.
; Details 80 | family<<8, 1=QNT, 2=PMS. Strict streams, <=16M pixels.
DecodeVnNative:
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
    mov dword [r12+INF_DETAIL],80
    cmp rdx,48
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    cmp dword [rsi],'QNT'
    je .qnt
    cmp word [rsi],'PM'
    je .pms
.unsupported:
    mov eax,4
    jmp .done
.qnt:
    mov dword [r12+INF_DETAIL],80+(1<<8)
    mov eax,[rsi+4]
    cmp eax,2
    ja .unsupported
    mov ebx,48
    mov r13,rsi
    test eax,eax
    jz .qfields
    mov ebx,[rsi+8]
    cmp ebx,44
    jb .bad
    add r13,4
.qfields:
    cmp dword [r13+0x18],24
    jne .unsupported
    mov r14d,[r13+0x10]
    mov r15d,[r13+0x14]
    mov eax,[r13+0x20]
    mov [rbp-72],rax
    cmp eax,6
    jb .bad
    mov eax,[r13+0x24]
    mov [rbp-80],rax
    add rax,[rbp-72]
    add rax,rbx
    cmp rax,[rbp-64]
    jne .bad
    lea rax,[rsi+rbx]
    mov [rbp-96],rax           ; RGB zlib
    call .geometry
    cmp eax,1
    jne .done
    mov eax,r14d
    inc eax
    and eax,-2
    mov [rbp-104],rax          ; padded row width
    mov ecx,r15d
    inc ecx
    and ecx,-2
    imul rax,rcx
    lea rax,[rax+rax*2]
    mov [rbp-112],rax          ; RGB filtered plane bytes
    mov rcx,[rbp-104]
    imul rcx,r15
    mov [rbp-120],rcx          ; alpha filtered bytes
    add rax,8192
    cmp qword [rbp-80],0
    je .qwork
    add rax,rcx
.qwork:
    call .workspace
    cmp eax,1
    jne .done
    call .budget
    test eax,eax
    jz .bad
    mov r8,[r12+INF_WORKPTR]
    add r8,8192
    mov [rbp-128],r8
    mov rcx,[rbp-96]
    mov rdx,[rbp-72]
    mov r9,[rbp-112]
    call VnZlib
    test eax,eax
    jz .bad
    cmp qword [rbp-80],0
    je .qscatter
    mov rcx,[rbp-96]
    add rcx,[rbp-72]
    mov rdx,[rbp-80]
    mov r8,[rbp-128]
    add r8,[rbp-112]
    mov r9,[rbp-120]
    call VnZlib
    test eax,eax
    jz .bad
.qscatter:
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
    mov eax,0xff000000
    rep stosd
    mov rsi,[rbp-128]
    xor ebx,ebx
.qchannel:
    xor r10d,r10d
.qpair:
    mov eax,r10d
    imul rax,r14
    mov rdi,[r12+INF_OUTPTR]
    lea rdi,[rdi+rax*4]
    add rdi,rbx
    xor edx,edx
.qcolumn:
    mov al,[rsi]
    mov [rdi+rdx*4],al
    lea eax,[r10+1]
    cmp eax,r15d
    jae .qsingle
    mov al,[rsi+1]
    lea rcx,[rdi+r14*4]
    mov [rcx+rdx*4],al
.qsingle:
    add rsi,2
    inc edx
    cmp edx,r14d
    jb .qcolumn
    test r14d,1
    jz .qnextpair
    add rsi,2
.qnextpair:
    add r10d,2
    cmp r10d,r15d
    jb .qpair
    inc ebx
    cmp ebx,3
    jb .qchannel
    ; alpha rows padded to even width
    cmp qword [rbp-80],0
    je .qrecon
    mov rdi,[r12+INF_OUTPTR]
    add rdi,3
    xor ebx,ebx
.qalpharow:
    xor edx,edx
.qalphacol:
    lodsb
    mov [rdi],al
    add rdi,4
    inc edx
    cmp edx,r14d
    jb .qalphacol
    test r14d,1
    jz .qalphaskip
    inc rsi
.qalphaskip:
    inc ebx
    cmp ebx,r15d
    jb .qalpharow
.qrecon:
    ; undo QNT predictor on BGRA words, opaque alpha set to 255.
    ; First row left difference, first column above, interior floor avg.
    mov rdi,[r12+INF_OUTPTR]
    mov rbx,r14
    shl rbx,2
    xor r10d,r10d
.qrr:
    xor r11d,r11d
.qrc:
    test r10d,r10d
    jnz .qnotfirstrow
    test r11d,r11d
    jz .qrnext
    vmovd xmm0,[rdi-4]
    jmp .qsub
.qnotfirstrow:
    mov rax,rdi
    sub rax,rbx
    vmovd xmm0,[rax]
    test r11d,r11d
    jz .qsub
    vmovd xmm1,[rdi-4]
    ; pavg rounds up; subtract lsb of XOR to obtain floor average
    vpxor xmm2,xmm0,xmm1
    vmovdqu xmm3,[rel VnByteOnesMask]
    vpand xmm2,xmm2,xmm3
    vpavgb xmm0,xmm0,xmm1
    vpsubb xmm0,xmm0,xmm2
.qsub:
    vmovd xmm1,[rdi]
    vpsubb xmm0,xmm0,xmm1
    vmovd eax,xmm0
    cmp qword [rbp-80],0
    jne .qrstore
    or eax,0xff000000
.qrstore:
    mov [rdi],eax
.qrnext:
    add rdi,4
    inc r11d
    cmp r11d,r14d
    jb .qrc
    inc r10d
    cmp r10d,r15d
    jb .qrr
    jmp .ok
.pms:
    mov dword [r12+INF_DETAIL],80+(2<<8)
    movzx eax,word [rsi+2]
    dec eax
    cmp eax,1
    ja .unsupported
    movzx eax,byte [rsi+6]
    cmp eax,8
    je .pbpp
    cmp eax,16
    jne .unsupported
.pbpp:
    mov [rbp-72],rax
    mov r14d,[rsi+0x18]
    mov r15d,[rsi+0x1c]
    mov ebx,[rsi+0x20]
    cmp ebx,48
    jb .bad
    cmp rbx,[rbp-64]
    jae .bad
    lea rbx,[rsi+rbx]
    mov eax,[rsi+0x24]
    mov [rbp-80],rax
    lea r13,[rsi+rax]
    mov [rbp-104],r13
    mov rax,[rbp-64]
    add rax,rsi
    mov [rbp-112],rax
    cmp qword [rbp-80],0
    jne .psecond
    cmp qword [rbp-72],16
    jne .bad
    mov r13,rax
    jmp .pcaps
.psecond:
    cmp qword [rbp-80],48
    jb .bad
    cmp r13,rax
    jae .bad
    cmp r13,rbx
    je .bad
    ja .pafter
    ; secondary before colour
    mov r13,rax
.pafter:
    cmp qword [rbp-72],8
    jne .pcaps
    mov rdx,[rbp-104]
    lea rcx,[rdx+768]
    cmp rcx,rax
    ja .bad
    cmp rdx,rbx
    ja .pafterpalette
    cmp rcx,rbx
    jne .bad
    jmp .pcaps
.pafterpalette:
    cmp rcx,rax
    jne .bad
.pcaps:
    mov [rbp-120],rbx
    call .geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    cmp qword [rbp-72],8
    je .pwork
    shl rax,1
    cmp qword [rbp-80],0
    je .pwork
    add rax,[rbp-88]
.pwork:
    call .workspace
    cmp eax,1
    jne .done
    call .budget
    test eax,eax
    jz .bad
    mov rdi,[r12+INF_WORKPTR]
    mov r8d,1
    cmp qword [rbp-72],8
    je .pdecode
    mov r8d,2
.pdecode:
    call VnPmsPlane
    test eax,eax
    jz .bad
    cmp qword [rbp-72],8
    je .pindex
    cmp qword [rbp-80],0
    je .pconvert
    mov rbx,[rbp-104]
    mov r13,[rbp-112]
    cmp rbx,[rbp-120]
    ja .palphadec
    mov r13,[rbp-120]
.palphadec:
    mov rdi,[r12+INF_WORKPTR]
    mov rax,[rbp-88]
    lea rdi,[rdi+rax*2]
    mov r8d,1
    call VnPmsPlane
    test eax,eax
    jz .bad
.pconvert:
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
    lea rbx,[rsi+rcx*2]
    xor r8d,r8d
.prgb:
    movzx eax,word [rsi+r8*2]
    mov edx,eax
    and edx,31
    mov r9d,edx
    shl edx,3
    shr r9d,2
    or edx,r9d
    mov r9d,eax
    shr r9d,5
    and r9d,63
    mov r10d,r9d
    shl r9d,2
    shr r10d,4
    or r9d,r10d
    shl r9d,8
    or edx,r9d
    shr eax,11
    mov r9d,eax
    shl eax,3
    shr r9d,2
    or eax,r9d
    shl eax,16
    or eax,edx
    mov edx,255
    cmp qword [rbp-80],0
    je .prgbopaque
    movzx edx,byte [rbx+r8]
.prgbopaque:
    shl edx,24
    or eax,edx
    mov [rdi+r8*4],eax
    inc r8
    cmp r8,rcx
    jb .prgb
    jmp .ok
.pindex:
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    mov rbx,[rbp-104]
    mov rcx,[rbp-88]
    xor edx,edx
.pidx:
    movzx eax,byte [rsi+rdx]
    lea rax,[rax+rax*2]
    movzx r8d,byte [rbx+rax]
    shl r8d,16
    movzx r9d,byte [rbx+rax+1]
    shl r9d,8
    or r8d,r9d
    movzx eax,byte [rbx+rax+2]
    or eax,r8d
    or eax,0xff000000
    mov [rdi+rdx*4],eax
    inc rdx
    cmp rdx,rcx
    jb .pidx
    jmp .ok
.geometry:
    xor eax,eax
    test r14d,r14d
    jz .georet
    test r15d,r15d
    jz .georet
    cmp r14d,32768
    ja .georet
    cmp r15d,32768
    ja .georet
    mov eax,r14d
    imul rax,r15
    cmp rax,16777216
    ja .geobad
    mov [rbp-88],rax
    mov [r12+INF_SRCW],r14d
    mov [r12+INF_OUTW],r14d
    mov [r12+INF_SRCH],r15d
    mov [r12+INF_OUTH],r15d
    shl rax,2
    cmp rax,[r12+INF_OUTCAP]
    ja .growpix
    cmp qword [r12+INF_OUTPTR],0
    je .geobad
    mov eax,1
.georet:
    ret
.geobad:
    xor eax,eax
    ret
.growpix:
    mov byte [r12+INF_DETAIL],16
    mov eax,2
    ret
.workspace:
    mov [r12+INF_WORKNEED],rax
    cmp rax,[r12+INF_WORKSIZE]
    ja .growwork
    cmp qword [r12+INF_WORKPTR],0
    je .growwork
    mov eax,1
    ret
.growwork:
    mov byte [r12+INF_DETAIL],17
    mov eax,3
    ret
.budget:
    mov rcx,r12
    call BudgetInit
    mov rdx,[rbp-88]
    shl rdx,3
    add rdx,[rbp-64]
    call BudgetCharge
    ret
.ok:
    mov dword [r12+INF_SCALE],1
    mov dword [r12+INF_FMT],'v'
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    vzeroupper
    mov rbx,[rbp-8]
    mov rsi,[rbp-16]
    mov rdi,[rbp-24]
    mov r12,[rbp-32]
    mov r13,[rbp-40]
    mov r14,[rbp-48]
    mov r15,[rbp-56]
    leave
    ret
align 16
VnByteOnesMask: times 16 db 1
; Strict zlib wrapper: existing DEFLATE decoder, exact consumption before
; four-byte Adler32 footer, FDICT/method/FCHECK checked by helper.
VnZlib:
    push rbp
    mov rbp,rsp
    sub rsp,96
    cmp rdx,6
    jb .fail
    movzx eax,byte [rcx]
    shr eax,4
    cmp eax,7
    ja .fail
    sub rdx,4
    mov eax,[rcx+rdx]
    bswap eax
    mov [rbp-8],eax
    mov [rbp-16],r8
    mov [rbp-24],r9
    mov rax,[r12+INF_WORKPTR]
    mov [rsp+32],rax
    mov [rsp+40],r12
    call PcxPsdInflateStrict
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    mov eax,1
    xor r8d,r8d
    test rdx,rdx
    jz .adlerdone
.adler:
    movzx r9d,byte [rcx]
    add eax,r9d
    cmp eax,65521
    jb .aok
    sub eax,65521
.aok:
    add r8d,eax
    cmp r8d,65521
    jb .bok
    sub r8d,65521
.bok:
    inc rcx
    dec rdx
    jnz .adler
.adlerdone:
    shl r8d,16
    or eax,r8d
    cmp eax,[rbp-8]
    jne .fail
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; PMS compressed plane. rbx input, r13 exact slice end, rdi work plane,
; r14/r15 width/height, r8 bytes/element. Every packet row-bounded.
VnPmsPlane:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-16],r8
    mov rax,r14
    imul rax,r8
    mov [rbp-24],rax
    mov qword [rbp-32],0
.row:
    mov qword [rbp-40],0
.control:
    cmp rbx,r13
    jae .bad
    movzx eax,byte [rbx]
    inc rbx
    mov ecx,1
    cmp eax,0xf8
    jb .literal
    cmp eax,0xfc
    jae .run
    cmp qword [rbp-16],1
    je .escaped
    cmp eax,0xf8
    je .escaped
    cmp eax,0xf9
    je .packed
    cmp qword [rbp-32],0
    je .bad
    mov rsi,rdi
    sub rsi,[rbp-24]
    cmp eax,0xfa
    jne .upperleft
    mov rax,[rbp-40]
    inc rax
    cmp rax,r14
    jae .bad
    add rsi,2
    jmp .copy
.upperleft:
    cmp qword [rbp-40],0
    je .bad
    sub rsi,2
    jmp .copy
.literal:
    cmp qword [rbp-16],1
    je .single
    cmp rbx,r13
    jae .bad
    movzx edx,byte [rbx]
    inc rbx
    shl edx,8
    or eax,edx
.single:
    mov edx,eax
    jmp .fill
.escaped:
    mov rax,rbx
    add rax,[rbp-16]
    cmp rax,r13
    ja .bad
    movzx edx,byte [rbx]
    cmp qword [rbp-16],1
    je .escok
    movzx edx,word [rbx]
.escok:
    add rbx,[rbp-16]
    jmp .fill
.run:
    cmp rbx,r13
    jae .bad
    movzx ecx,byte [rbx]
    inc rbx
    add ecx,2
    cmp qword [rbp-16],2
    je .runcount
    inc ecx
.runcount:
    cmp eax,0xfe
    jb .pattern
    mov rdx,1
    cmp eax,0xff
    je .prevrow
    inc edx
.prevrow:
    cmp [rbp-32],rdx
    jb .bad
    imul rdx,[rbp-24]
    mov rsi,rdi
    sub rsi,rdx
.copy:
    mov rax,[rbp-40]
    add rax,rcx
    cmp rax,r14
    ja .bad
    mov [rbp-40],rax
    imul rcx,[rbp-16]
    rep movsb
    jmp .next
.pattern:
    cmp eax,0xfc
    je .alternating
    inc ecx
    mov rax,rbx
    add rax,[rbp-16]
    cmp rax,r13
    ja .bad
    movzx edx,byte [rbx]
    cmp qword [rbp-16],1
    je .repeatvalue
    movzx edx,word [rbx]
.repeatvalue:
    add rbx,[rbp-16]
.fill:
    mov rax,[rbp-40]
    add rax,rcx
    cmp rax,r14
    ja .bad
    mov [rbp-40],rax
    mov eax,edx
    cmp qword [rbp-16],1
    jne .fillword
    rep stosb
    jmp .next
.fillword:
    rep stosw
    jmp .next
.alternating:
    shl ecx,1
    mov rax,[rbp-40]
    add rax,rcx
    cmp rax,r14
    ja .bad
    mov [rbp-40],rax
    mov rax,[rbp-16]
    shl rax,1
    lea rdx,[rbx+rax]
    cmp rdx,r13
    ja .bad
    shr ecx,1
    cmp qword [rbp-16],1
    jne .altword
    movzx eax,word [rbx]
    rep stosw
    mov rbx,rdx
    jmp .next
.altword:
    mov eax,[rbx]
    rep stosd
    mov rbx,rdx
    jmp .next
.packed:
    lea rax,[rbx+2]
    cmp rax,r13
    ja .bad
    movzx ecx,byte [rbx]
    inc ecx
    inc rbx
    mov rax,[rbp-40]
    add rax,rcx
    cmp rax,r14
    ja .bad
    mov [rbp-40],rax
    lea rax,[rbx+rcx+1]
    cmp rax,r13
    ja .bad
    movzx eax,byte [rbx]
    inc rbx
    mov edx,eax
    and edx,0xe0
    shl edx,8
    mov r9d,eax
    and r9d,0x18
    shl r9d,6
    or edx,r9d
    and eax,7
    shl eax,2
    or edx,eax
.packloop:
    movzx eax,byte [rbx]
    inc rbx
    mov r9d,eax
    and r9d,0xc0
    shl r9d,5
    mov r10d,eax
    and r10d,0x3c
    shl r10d,3
    or r9d,r10d
    and eax,3
    or eax,r9d
    or eax,edx
    stosw
    dec ecx
    jnz .packloop
.next:
    cmp [rbp-40],r14
    jb .control
    inc qword [rbp-32]
    cmp [rbp-32],r15
    jb .row
    cmp rbx,r13
    jne .bad
    mov eax,1
    leave
    ret
.bad:
    xor eax,eax
    leave
    ret
