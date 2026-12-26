; Native standalone D.O. images. Format facts: GARbro ImageGGA/GGS/VRS
; and LzssStream (morkt, MIT). Original NASM implementation.
; Same Win64 ABI/frame as DecodeVnNative, arg5 = NUL extension.
DecodeVnMoreNative:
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
    mov [rbp-72],rcx
    mov dword [r12+INF_DETAIL],80
    cmp rdx,8
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    lea r13,[rsi+rdx]
    mov rax,[rbp+48]
    test rax,rax
    jz .unsupported
    movzx ecx,byte [rax]
    test ecx,ecx
    jz .unsupported
    movzx edx,byte [rax+1]
    test edx,edx
    jz .unsupported
    movzx r8d,byte [rax+2]
    test r8d,r8d
    jz .unsupported
    cmp byte [rax+3],0
    jne .unsupported
    shl edx,8
    shl r8d,16
    or ecx,edx
    or ecx,r8d
    or ecx,0x202020
    cmp ecx,'gga'
    je .gga
    cmp ecx,'ggs'
    je .ggs
    cmp ecx,'vrs'
    je .vrs
    cmp ecx,'pdt'
    je .pdt
    cmp ecx,'rc8'
    je .rc8
.unsupported:
    jmp DecodeVnNative.unsupported
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
.ok:
    jmp DecodeVnNative.ok
; GGA: x,y,w,h,unpackedSize, Okumura LZSS zero ring 4096,
; initial write index 0xfee. BGR24 top-down.
.gga:
    mov dword [r12+INF_DETAIL],80+(3<<8)
    cmp qword [rbp-64],14
    jb .bad
    mov eax,[rsi]
    test eax,0x80008000
    jnz .bad
    movzx r14d,word [rsi+4]
    movzx r15d,word [rsi+6]
    cmp r14d,0x7fff
    ja .bad
    cmp r15d,0x7fff
    ja .bad
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    lea rax,[rax+rax*2]
    cmp eax,[rsi+8]
    jne .bad
    mov [rbp-96],rax
    add rax,4096
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    lea rbx,[rsi+12]
    mov rdi,[r12+INF_WORKPTR]
    mov rsi,rdi
    xor eax,eax
    mov ecx,512
    rep stosq
    mov r11,rdi
    add r11,[rbp-96]
    mov r8d,0xfee
    xor r9d,r9d
.ggactl:
    cmp rdi,r11
    je .ggaend
    test r9d,0x100
    jnz .ggabit
    cmp rbx,r13
    jae .bad
    movzx r9d,byte [rbx]
    inc rbx
    or r9d,0xff00
.ggabit:
    test r9d,1
    jz .ggamatch
    cmp rbx,r13
    jae .bad
    mov al,[rbx]
    inc rbx
    stosb
    mov [rsi+r8],al
    inc r8d
    and r8d,4095
    shr r9d,1
    jmp .ggactl
.ggamatch:
    lea rax,[rbx+2]
    cmp rax,r13
    ja .bad
    movzx edx,word [rbx]
    add rbx,2
    mov ecx,edx
    shr ecx,8
    and ecx,15
    add ecx,3
    mov r10d,edx
    and r10d,255
    shr edx,4
    and edx,0xf00
    or r10d,edx
    lea rax,[rdi+rcx]
    cmp rax,r11
    ja .bad
.ggamloop:
    mov al,[rsi+r10]
    stosb
    mov [rsi+r8],al
    inc r10d
    and r10d,4095
    inc r8d
    and r8d,4095
    dec ecx
    jnz .ggamloop
    shr r9d,1
    jmp .ggactl
.ggaend:
    cmp rbx,r13
    jne .bad
    add rsi,4096
    jmp .bgrconvert
; GGS: BGR interleaved per-channel RLE/copy. Skip leaves zero.
; Only skips preserving channel alignment accepted.
.ggs:
    mov dword [r12+INF_DETAIL],80+(4<<8)
    mov eax,[rsi]
    test eax,0x80008000
    jnz .bad
    movzx r14d,word [rsi+4]
    movzx r15d,word [rsi+6]
    cmp r14d,0x4000
    ja .bad
    cmp r15d,0x4000
    ja .bad
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    lea rax,[rax+rax*2]
    mov [rbp-96],rax
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    lea rbx,[rsi+8]
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,rsi
    mov rcx,[rbp-96]
    xor eax,eax
    rep stosb
    xor r11d,r11d
.ggsplane:
    lea rdi,[rsi+r11]
    mov r10,[rbp-88]
.ggsctl:
    test r10,r10
    jz .ggsnext
    cmp rbx,r13
    jae .bad
    movzx eax,byte [rbx]
    inc rbx
    cmp eax,4
    ja .ggslit
    cmp eax,3
    jae .ggsskip
    lea rdx,[rbx+2]
    cmp rdx,r13
    ja .bad
    movzx ecx,byte [rbx]
    inc rbx
    test ecx,ecx
    jz .bad
    cmp rcx,r10
    ja .bad
    sub r10,rcx
    test eax,eax
    jz .ggsrepeat
    cmp eax,1
    jne .ggsmatch16
    movzx r9d,byte [rbx]
    inc rbx
    jmp .ggsmatch
.ggsmatch16:
    lea rdx,[rbx+2]
    cmp rdx,r13
    ja .bad
    movzx r9d,word [rbx]
    add rbx,2
.ggsmatch:
    test r9d,r9d
    jz .bad
    mov rdx,rdi
    sub rdx,rsi
    cmp rdx,r9
    jb .bad
    mov rdx,rdi
    sub rdx,r9
.ggsmatchloop:
    mov al,[rdx]
    mov [rdi],al
    add rdi,3
    add rdx,3
    dec ecx
    jnz .ggsmatchloop
    jmp .ggsctl
.ggsrepeat:
    mov al,[rbx]
    inc rbx
.ggsreploop:
    mov [rdi],al
    add rdi,3
    dec ecx
    jnz .ggsreploop
    jmp .ggsctl
.ggslit:
    sub eax,4
    mov ecx,eax
    cmp rcx,r10
    ja .bad
    lea rdx,[rbx+rcx]
    cmp rdx,r13
    ja .bad
    sub r10,rcx
.ggslitloop:
    mov al,[rbx]
    inc rbx
    mov [rdi],al
    add rdi,3
    dec ecx
    jnz .ggslitloop
    jmp .ggsctl
.ggsskip:
    cmp rbx,r13
    jae .bad
    cmp eax,4
    jne .ggsskip8
    lea rdx,[rbx+2]
    cmp rdx,r13
    ja .bad
    movzx eax,word [rbx]
    add rbx,2
    jmp .ggsskipcheck
.ggsskip8:
    movzx eax,byte [rbx]
    inc rbx
.ggsskipcheck:
    test eax,eax
    jz .bad
    mov r8d,eax
    xor edx,edx
    mov ecx,3
    div ecx
    test edx,edx
    jnz .unsupported
    cmp rax,r10
    ja .bad
    sub r10,rax
    add rdi,r8
    jmp .ggsctl
.ggsnext:
    inc r11d
    cmp r11d,3
    jb .ggsplane
    cmp rbx,r13
    jne .bad
.bgrconvert:
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
.bgrloop:
    movzx eax,word [rsi]
    movzx edx,byte [rsi+2]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    stosd
    add rsi,3
    dec rcx
    jnz .bgrloop
    jmp .ok
; VRS/DO: DO NUL NUL, B,R,G palette, LZ and literals.
.vrs:
    mov dword [r12+INF_DETAIL],80+(5<<8)
    cmp qword [rbp-64],781
    jb .bad
    cmp dword [rsi],'DO'
    jne .unsupported
    movzx r14d,word [rsi+4]
    movzx r15d,word [rsi+6]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    lea rbx,[rsi+780]
    lea rax,[rsi+12]
    mov [rbp-104],rax
    mov rdi,[r12+INF_WORKPTR]
    mov r11,rdi
    add r11,[rbp-88]
.vrsctl:
    cmp rdi,r11
    je .vrsend
    cmp rbx,r13
    jae .bad
    movzx eax,byte [rbx]
    inc rbx
    mov edx,eax
    and edx,63
    test eax,128
    jnz .vrsreference
    test edx,edx
    jnz .vrsshort
    cmp rbx,r13
    jae .bad
    movzx edx,byte [rbx]
    inc rbx
    add edx,64
.vrsshort:
    test eax,64
    jnz .vrsrepeat
    lea rcx,[rbx+rdx]
    cmp rcx,r13
    ja .bad
    lea rcx,[rdi+rdx]
    cmp rcx,r11
    ja .bad
    mov rsi,rbx
    mov ecx,edx
    rep movsb
    mov rbx,rsi
    jmp .vrsctl
.vrsrepeat:
    inc edx
    mov r9d,1
    jmp .vrscopy
.vrsreference:
    cmp rbx,r13
    jae .bad
    mov r9d,eax
    and r9d,15
    shl r9d,8
    movzx edx,byte [rbx]
    inc rbx
    or r9d,edx
    inc r9d
    shr eax,4
    and eax,7
    mov edx,eax
    test edx,edx
    jnz .vrslen
    cmp rbx,r13
    jae .bad
    movzx edx,byte [rbx]
    inc rbx
    add edx,8
.vrslen:
    add edx,2
.vrscopy:
    mov rcx,rdi
    sub rcx,[r12+INF_WORKPTR]
    cmp rcx,r9
    jb .bad
    lea rcx,[rdi+rdx]
    cmp rcx,r11
    ja .bad
    mov rsi,rdi
    sub rsi,r9
    mov ecx,edx
    rep movsb
    jmp .vrsctl
.vrsend:
    cmp rbx,r13
    jne .bad
    mov rbx,[rbp-104]
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
.vrsconvert:
    lodsb
    movzx eax,al
    lea rax,[rax+rax*2]
    movzx edx,byte [rbx+rax]
    movzx r8d,byte [rbx+rax+1]
    shl r8d,16
    or edx,r8d
    movzx eax,byte [rbx+rax+2]
    shl eax,8
    or eax,edx
    or eax,0xff000000
    stosd
    dec rcx
    jnz .vrsconvert
    jmp .ok
; PDT10: packed BGR literal or pixel-distance LZ, optional alpha
; plane. PDT11: palette BGRX, 16 distances, index plane, opaque only.
; Source: GARbro ImagePDT.cs, Image.cs palette documentation.
.pdt:
    mov dword [r12+INF_DETAIL],80+(6<<8)
    cmp qword [rbp-64],33
    jb .bad
    cmp dword [rsi],'PDT1'
    jne .unsupported
    movzx eax,byte [rsi+4]
    sub eax,'0'
    cmp eax,1
    ja .unsupported
    mov [rbp-112],rax
    mov r14d,[rsi+12]
    mov r15d,[rsi+16]
    mov eax,[rsi+28]
    mov [rbp-120],rax
    test rax,rax
    jz .pdtcaps
    cmp qword [rbp-112],0
    jne .unsupported
    cmp eax,32
    jbe .bad
    cmp rax,[rbp-64]
    jae .bad
.pdtcaps:
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    cmp qword [rbp-112],1
    je .pdt11
    lea rbx,[rsi+32]
    mov [rbp-128],r13
    cmp qword [rbp-120],0
    je .pdt10start
    mov r13,rsi
    add r13,[rbp-120]
.pdt10start:
    mov rdi,[r12+INF_OUTPTR]
    mov rax,[rbp-88]
    lea r11,[rdi+rax*4]
    xor r8d,r8d
    xor r9d,r9d
.pdt10ctl:
    cmp rdi,r11
    je .pdt10end
    call .msbbit
    jc .bad
    test eax,eax
    jz .pdt10match
    lea rax,[rbx+3]
    cmp rax,r13
    ja .bad
    movzx eax,word [rbx]
    movzx ecx,byte [rbx+2]
    shl ecx,16
    or eax,ecx
    or eax,0xff000000
    stosd
    add rbx,3
    jmp .pdt10ctl
.pdt10match:
    lea rax,[rbx+2]
    cmp rax,r13
    ja .bad
    movzx eax,word [rbx]
    add rbx,2
    mov ecx,eax
    and ecx,15
    inc ecx
    shr eax,4
    inc eax
    shl eax,2
    mov rdx,rdi
    sub rdx,[r12+INF_OUTPTR]
    cmp rdx,rax
    jb .bad
    lea rdx,[rdi+rcx*4]
    cmp rdx,r11
    ja .bad
    mov rsi,rdi
    sub rsi,rax
    rep movsd
    jmp .pdt10ctl
.pdt10end:
    cmp rbx,r13
    jne .bad
    cmp qword [rbp-120],0
    je .ok
    mov rbx,r13
    mov r13,[rbp-128]
    mov rdi,[r12+INF_WORKPTR]
    mov r11,rdi
    add r11,[rbp-88]
    xor r8d,r8d
    xor r9d,r9d
.pdtalpha:
    cmp rdi,r11
    je .pdtalphaend
    call .msbbit
    jc .bad
    test eax,eax
    jz .pdtamatch
    cmp rbx,r13
    jae .bad
    mov al,[rbx]
    inc rbx
    stosb
    jmp .pdtalpha
.pdtamatch:
    lea rax,[rbx+2]
    cmp rax,r13
    ja .bad
    movzx ecx,byte [rbx]
    add ecx,2
    movzx eax,byte [rbx+1]
    inc eax
    add rbx,2
    mov rdx,rdi
    sub rdx,[r12+INF_WORKPTR]
    cmp rdx,rax
    jb .bad
    lea rdx,[rdi+rcx]
    cmp rdx,r11
    ja .bad
    mov rsi,rdi
    sub rsi,rax
    rep movsb
    jmp .pdtalpha
.pdtalphaend:
    cmp rbx,r13
    jne .bad
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    add rdi,3
    mov rcx,[rbp-88]
.pdtaapply:
    lodsb
    mov [rdi],al
    add rdi,4
    dec rcx
    jnz .pdtaapply
    jmp .ok
.pdt11:
    cmp qword [rbp-64],1121
    jb .bad
    lea rbx,[rsi+1120]
    lea rax,[rsi+1056]
    mov [rbp-104],rax
    mov rdi,[r12+INF_WORKPTR]
    mov r11,rdi
    add r11,[rbp-88]
    xor r8d,r8d
    xor r9d,r9d
.pdt11ctl:
    cmp rdi,r11
    je .pdt11end
    call .msbbit
    jc .bad
    test eax,eax
    jz .pdt11match
    cmp rbx,r13
    jae .bad
    mov al,[rbx]
    inc rbx
    stosb
    jmp .pdt11ctl
.pdt11match:
    cmp rbx,r13
    jae .bad
    movzx eax,byte [rbx]
    inc rbx
    mov ecx,eax
    shr ecx,4
    add ecx,2
    lea rdx,[rdi+rcx]
    cmp rdx,r11
    ja .bad
    and eax,15
    mov rdx,[rbp-104]
    mov eax,[rdx+rax*4]
    test eax,eax
    jz .bad
    cmp rax,[rbp-88]
    ja .bad
    mov rdx,rdi
    sub rdx,[r12+INF_WORKPTR]
    cmp rdx,rax
    jae .pdt11copy
    ; Reference decoder defines unfilled prefix as zero.
    mov r10,rax
    sub r10,rdx
    cmp r10,rcx
    cmova r10,rcx
    sub rcx,r10
    mov rdx,rcx
    mov rcx,r10
    mov r10,rax
    xor eax,eax
    rep stosb
    mov rax,r10
    mov rcx,rdx
    test ecx,ecx
    jz .pdt11ctl
.pdt11copy:
    mov rsi,rdi
    sub rsi,rax
    rep movsb
    jmp .pdt11ctl
.pdt11end:
    cmp rbx,r13
    jne .bad
    mov rbx,[rbp-72]
    add rbx,32
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
.pdt11convert:
    lodsb
    movzx eax,al
    mov eax,[rbx+rax*4]
    or eax,0xff000000
    stosd
    dec rcx
    jnz .pdt11convert
    jmp .ok
.msbbit:
    shr r9d,1
    jnz .msbgot
    cmp rbx,r13
    jae .msbfail
    movzx r8d,byte [rbx]
    inc rbx
    mov r9d,128
.msbgot:
    mov eax,r8d
    and eax,r9d
    clc
    ret
.msbfail:
    stc
    ret
; RC8 indexed RGB24 palette. First packet literal one byte, control
; thereafter; signed shift table combines dx and previous row.
; Source: GARbro ImageRC8.cs (morkt, MIT).
.rc8:
    mov dword [r12+INF_DETAIL],80+(7<<8)
    cmp qword [rbp-64],789
    jb .bad
    cmp dword [rsi],0x9a925a98
    jne .unsupported
    cmp dword [rsi+4],'8_00'
    jne .unsupported
    mov r14d,[rsi+8]
    mov r15d,[rsi+12]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,[rbp-88]
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    lea rbx,[rsi+788]
    mov rdi,[r12+INF_WORKPTR]
    mov r11,rdi
    add r11,[rbp-88]
    mov ecx,1
.rc8literal:
    lea rdx,[rdi+rcx]
    cmp rdx,r11
    ja .bad
    lea rdx,[rbx+rcx]
    cmp rdx,r13
    ja .bad
    mov rsi,rbx
    rep movsb
    mov rbx,rsi
.rc8ctl:
    cmp rdi,r11
    je .rc8end
    cmp rbx,r13
    jae .bad
    movzx eax,byte [rbx]
    inc rbx
    test eax,128
    jnz .rc8copy
    mov ecx,eax
    cmp ecx,127
    jne .rc8litlen
    lea rdx,[rbx+2]
    cmp rdx,r13
    ja .bad
    movzx eax,word [rbx]
    add rbx,2
    add ecx,eax
.rc8litlen:
    inc ecx
    jmp .rc8literal
.rc8copy:
    mov ecx,eax
    and ecx,7
    shr eax,3
    and eax,15
    lea rdx,[rel VnRc8Shift]
    movsx eax,byte [rdx+rax]
    mov edx,eax
    and edx,15
    sar eax,4
    imul edx,r14d
    sub eax,edx
    jns .bad
    neg eax
    mov r10d,eax
    cmp ecx,7
    jne .rc8copylen
    lea rdx,[rbx+2]
    cmp rdx,r13
    ja .bad
    movzx eax,word [rbx]
    add rbx,2
    add ecx,eax
.rc8copylen:
    add ecx,3
    mov rdx,rdi
    sub rdx,[r12+INF_WORKPTR]
    cmp rdx,r10
    jb .bad
    lea rdx,[rdi+rcx]
    cmp rdx,r11
    ja .bad
    mov rsi,rdi
    sub rsi,r10
    rep movsb
    jmp .rc8ctl
.rc8end:
    cmp rbx,r13
    jne .bad
    mov rbx,[rbp-72]
    add rbx,20
    mov rsi,[r12+INF_WORKPTR]
    mov rdi,[r12+INF_OUTPTR]
    mov rcx,[rbp-88]
.rc8convert:
    lodsb
    movzx eax,al
    lea rax,[rax+rax*2]
    movzx edx,byte [rbx+rax]
    shl edx,16
    movzx r8d,byte [rbx+rax+1]
    shl r8d,8
    or edx,r8d
    movzx eax,byte [rbx+rax+2]
    or eax,edx
    or eax,0xff000000
    stosd
    dec rcx
    jnz .rc8convert
    jmp .ok
VnRc8Shift: db -16,-32,-48,-64,49,33,17,1,-15,-31,-47,34,18,2,-14,-30
