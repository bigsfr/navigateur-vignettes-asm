; KiriKiri TLG6.0 3/4-channel Golomb, straight-alpha/opaque. No external
; table or file. Original implementation: bounds-checked bit reader,
; matrix transform and SIMD bytewise MED/AVG; normative parameters from
; KiriKiri's public format implementation, tested with its independent writer.
; Inherits DecodeVnTlgNative's Win64 frame, RSI=raw chunk, R13=end.
VnTlg6:
    sub rsp,256
    cmp word [rsi+8],'aw'
    jne .unsupported
    cmp byte [rsi+10],0x1a
    jne .unsupported
    lea rax,[rsi+31]
    cmp rax,r13
    ja .bad
    movzx eax,byte [rsi+11]
    cmp eax,3
    jb .unsupported
    cmp eax,4
    ja .unsupported
    mov [rbp-224],eax            ; channels
    mov eax,[rsi+11]
    shr eax,8
    jnz .unsupported
    mov r14d,[rsi+15]
    mov r15d,[rsi+19]
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov eax,[rsi+23]
    test eax,eax
    jz .bad
    cmp eax,0x3fffffff
    ja .bad
    mov [rbp-228],eax            ; max payload bits
    mov eax,[rsi+27]
    test eax,eax
    jz .bad
    lea rbx,[rsi+31]
    lea r10,[rbx+rax]
    cmp r10,r13
    ja .bad
    mov [rbp-240],r10            ; first compressed plane
    lea eax,[r14d+7]
    shr eax,3
    mov [rbp-244],eax            ; blocks per row
    lea ecx,[r15d+7]
    shr ecx,3
    imul eax,ecx
    mov [rbp-128],rax            ; reuse TLG5 slide's expected bytes
    lea rax,[rax+4096]
    lea rcx,[r14*4]
    shl rcx,3                    ; 8 rows of 4 byte residuals
    add rax,rcx
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    ; format's ring initially contains 32 x 16 pairs of uniform words.
    mov rdi,[r12+INF_WORKPTR]
    xor ecx,ecx
.ring:
    mov eax,ecx
    shr eax,4
    imul eax,0x01010101
    stosd
    mov eax,ecx
    and eax,15
    imul eax,0x01010101
    stosd
    inc ecx
    cmp ecx,512
    jb .ring
    mov [rbp-256],rdi            ; current strip's filter array
    mov rax,rdi
    add rax,[rbp-128]
    mov [rbp-264],rax            ; residual workspace
    mov qword [rbp-152],0
    mov r10,[rbp-240]
    call DecodeVnTlgNative.slide
    test eax,eax
    jz .bad
    mov dword [rbp-268],0        ; row at strip start
.strip:
    mov eax,[r12+INF_OUTH]
    sub eax,[rbp-268]
    mov ecx,8
    cmp eax,ecx
    cmova eax,ecx
    mov [rbp-272],eax
    imul eax,[r12+INF_OUTW]
    mov [rbp-276],eax
    mov ecx,eax
    mov rdi,[rbp-264]
    xor eax,eax
    rep stosd
    mov dword [rbp-280],0        ; channel
.plane:
    mov rdi,[rbp-240]
    lea rax,[rdi+4]
    cmp rax,r13
    ja .bad
    mov r11d,[rdi]
    add rdi,4
    test r11d,0xc0000000
    jnz .unsupported
    test r11d,r11d
    jz .bad
    cmp r11d,[rbp-228]
    ja .bad
    lea eax,[r11d+7]
    shr eax,3
    add rax,rdi
    cmp rax,r13
    ja .bad
    mov [rbp-240],rax
    mov rsi,[rbp-264]
    mov eax,[rbp-280]
    add rsi,rax
    xor r10d,r10d                ; bit position
    mov r8d,1
    call .bits
    jc .bad
    mov [rbp-284],eax            ; 0 = zero run
    mov dword [rbp-288],0        ; adaptive sum
    mov dword [rbp-292],3        ; state
    mov ebx,[rbp-276]            ; residual count remaining
.run:
    xor r14d,r14d
.gamma:
    mov r8d,1
    call .bits
    jc .bad
    test eax,eax
    jnz .gammalow
    inc r14d
    cmp r14d,21                  ; strip max 262144 pixels
    jae .bad
    jmp .gamma
.gammalow:
    mov r8d,r14d
    call .bits
    jc .bad
    bts eax,r14d
    mov r14d,eax                 ; run length
    cmp ebx,eax
    jb .bad
    sub ebx,eax
    cmp dword [rbp-284],0
    jne .symbol
    lea rsi,[rsi+rax*4]          ; strip cleared at entry
    jmp .nextrun
.symbol:
    mov eax,[rbp-292]
    shl eax,4                    ; eight 16-bit boundaries per state
    lea rdx,[VnTlg6Limits]
    add rdx,rax
    xor r15d,r15d
    mov eax,[rbp-288]
.k:
    cmp ax,[rdx+r15*2]
    jb .unary
    inc r15d
    cmp r15d,8
    jb .k
.unary:
    mov eax,r10d
    and eax,-8
    add eax,32
    mov [rbp-296],eax            ; aligned escape marker location
    xor edx,edx
.qbit:
    cmp r10d,[rbp-296]
    jae .escape
    mov r8d,1
    call .bits
    jc .bad
    test eax,eax
    jnz .rice
    inc edx
    jmp .qbit
.escape:
    mov r8d,8
    call .bits
    jc .bad
    mov edx,eax
.rice:
    mov r8d,r15d
    call .bits
    jc .bad
    mov ecx,r15d
    shl edx,cl
    add eax,edx
    cmp eax,254
    ja .bad
    mov edx,eax
    shr eax,1
    add [rbp-288],eax
    inc eax
    test dl,1
    jnz .positive
    neg eax
.positive:
    mov [rsi],al
    add rsi,4
    dec dword [rbp-292]
    jns .stateok
    mov dword [rbp-292],3
    shr dword [rbp-288],1
.stateok:
    cmp dword [rbp-288],1024
    jae .bad
    dec r14d
    jnz .symbol
.nextrun:
    xor dword [rbp-284],1
    test ebx,ebx
    jnz .run
    cmp r10d,r11d
    jne .bad
    inc dword [rbp-280]
    mov eax,[rbp-280]
    cmp eax,[rbp-224]
    jb .plane
    ; Inverse scan: odd block columns traverse strip rows from the
    ; other end, odd image rows traverse the block from right to left.
    mov dword [rbp-300],0        ; local row
.rows:
    mov eax,[rbp-268]
    add eax,[rbp-300]
    mov [rbp-304],eax
    imul eax,[r12+INF_OUTW]
    mov rdi,[r12+INF_OUTPTR]
    lea rdi,[rdi+rax*4]
    mov edx,[r12+INF_OUTW]
    shl rdx,2
    mov rsi,rdi
    sub rsi,rdx                 ; predecessor address (not read in row 0)
    mov eax,0xff000000
    cmp dword [rbp-224],3
    je .seed
    xor eax,eax
.seed:
    movd xmm3,eax               ; left
    movd xmm4,eax               ; above-left
    movd xmm5,eax               ; constant for top row
    mov dword [rbp-308],0        ; block column
.bcol:
    mov ebx,[rbp-308]
    mov eax,[r12+INF_OUTW]
    mov ecx,ebx
    shl ecx,3
    sub eax,ecx
    mov edx,8
    cmp eax,edx
    cmova eax,edx
    mov r14d,eax                ; block width
    mov edx,[rbp-300]
    test bl,1
    jz .dir
    neg edx
    add edx,[rbp-272]
    dec edx
.dir:
    imul edx,r14d
    imul ecx,[rbp-272]
    add edx,ecx
    mov r9d,4
    test dword [rbp-304],1
    jz .step
    lea edx,[rdx+r14-1]
    neg r9
.step:
    mov r8,[rbp-264]
    lea r8,[r8+rdx*4]
    mov rax,[rbp-256]
    movzx eax,byte [rax+rbx]
    cmp eax,31
    ja .bad
    mov [rbp-312],eax
    shr eax,1
    imul eax,9
    lea r11,[VnTlg6Matrix]
    add r11,rax
.px:
    movzx ebx,byte [r8]
    movzx edx,byte [r8+1]
    movzx ecx,byte [r8+2]
    xor r15d,r15d
%assign vn_tlg6_ch 0
%rep 3
    movzx eax,byte [r11+vn_tlg6_ch*3]
    imul eax,ebx
    movzx r10d,byte [r11+vn_tlg6_ch*3+1]
    imul r10d,edx
    add eax,r10d
    movzx r10d,byte [r11+vn_tlg6_ch*3+2]
    imul r10d,ecx
    add eax,r10d
    movzx eax,al
    shl eax,vn_tlg6_ch*8
    or r15d,eax
%assign vn_tlg6_ch vn_tlg6_ch+1
%endrep
%undef vn_tlg6_ch
    movzx eax,byte [r8+3]
    shl eax,24
    or eax,r15d
    movd xmm2,eax
    movdqa xmm1,xmm5
    cmp dword [rbp-304],0
    je .top
    movd xmm1,[rsi]
.top:
    movdqa xmm0,xmm3
    test dword [rbp-312],1
    jz .med
    pavgb xmm0,xmm1
    jmp .add
.med:
    movdqa xmm2,xmm0            ; temporaries, restore residual below
    pminub xmm2,xmm1
    pmaxub xmm0,xmm1
    pmaxub xmm4,xmm2
    pminub xmm4,xmm0
    paddb xmm0,xmm2
    psubb xmm0,xmm4
    movd xmm2,eax
.add:
    paddb xmm0,xmm2
    movdqa xmm3,xmm0
    movdqa xmm4,xmm1
    movd [rdi],xmm0
    add rdi,4
    add rsi,4
    add r8,r9
    dec r14d
    jnz .px
    inc dword [rbp-308]
    mov eax,[rbp-308]
    cmp eax,[rbp-244]
    jb .bcol
    inc dword [rbp-300]
    mov eax,[rbp-300]
    cmp eax,[rbp-272]
    jb .rows
    mov eax,[rbp-244]
    add [rbp-256],rax
    mov eax,[rbp-272]
    add [rbp-268],eax
    mov eax,[rbp-268]
    cmp eax,[r12+INF_OUTH]
    jb .strip
    mov rax,[rbp-240]
    cmp rax,r13
    jne .bad
    cmp qword [rbp-136],0
    je .ok
    mov rcx,[rbp-88]
    mov rdi,[r12+INF_OUTPTR]
.alpha:
    mov byte [rdi+3],255
    add rdi,4
    dec rcx
    jnz .alpha
.ok:
    jmp DecodeVnNative.ok
.bad:
    jmp DecodeVnNative.bad
.unsupported:
    jmp DecodeVnNative.unsupported
.done:
    jmp DecodeVnNative.done
; Bit count <=20, LSB first. Only reads a byte after testing complete range.
; RDI: bytes, R10D: bit cursor, R11D: limit, R8D: count. Return EAX/CF.
.bits:
    lea eax,[r10d+r8d]
    cmp eax,r11d
    ja .short
    xor eax,eax
    xor ecx,ecx
    test r8d,r8d
    jz .good
.bit:
    mov r9d,r10d
    shr r9d,3
    movzx r9d,byte [rdi+r9]
    push rcx
    mov ecx,r10d
    and ecx,7
    shr r9d,cl
    pop rcx
    and r9d,1
    shl r9d,cl
    or eax,r9d
    inc r10d
    inc ecx
    cmp ecx,r8d
    jb .bit
.good:
    clc
    ret
.short:
    stc
    ret
align 16
VnTlg6Limits:
    dw 3,10,25,52,115,223,446,894
    dw 3,8,21,45,96,191,383,767
    dw 2,7,19,40,79,165,320,640
    dw 2,5,14,32,65,126,255,513
VnTlg6Matrix:
    db 1,0,0,0,1,0,0,0,1
    db 1,1,0,0,1,0,0,1,1
    db 1,0,0,1,1,0,1,1,1
    db 1,1,1,0,1,1,0,0,1
    db 1,0,1,1,1,1,1,1,2
    db 1,0,1,1,1,1,0,0,1
    db 1,1,0,0,1,0,0,0,1
    db 1,0,0,1,1,0,0,0,1
    db 1,0,0,0,1,0,0,1,1
    db 2,1,1,1,1,1,1,0,1
    db 1,0,1,0,1,1,0,0,1
    db 1,0,0,1,1,0,1,0,1
    db 1,0,0,1,1,1,1,0,1
    db 1,1,0,1,2,1,1,1,1
    db 1,1,1,0,1,1,1,1,2
    db 1,0,0,2,1,0,2,0,1
