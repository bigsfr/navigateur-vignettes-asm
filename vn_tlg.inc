; Native KiriKiri TLG5.0 raw and TLG0.0 structured wrapper.
; Format facts: official krkrz visual/SaveTLG5.cpp, LoadTLG.cpp
; (W.Dee and contributors). Original NASM implementation, no code copied.
; BGRA straight; additive alpha mode rejected, no neighbor files.
DecodeVnTlgNative:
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
    mov dword [r12+INF_DETAIL],80+(8<<8)
    cmp rdx,11
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    lea r13,[rsi+rdx]
    mov qword [rbp-136],0        ; mode: absent/alpha=0, opaque=1
    mov qword [rbp-184],0        ; mode tag already present?
    mov rax,0x7300302e30474c54   ; TLG0.0 NUL s
    cmp [rsi],rax
    jne .raw
    cmp word [rsi+8],'ds'
    jne .unsupported
    cmp byte [rsi+10],0x1a
    jne .unsupported
    cmp rdx,39
    jb .bad
    mov eax,[rsi+11]
    cmp eax,24
    jb .bad
    lea rcx,[rsi+15+rax]
    cmp rcx,r13
    ja .bad
    mov rax,r13
    sub rax,rcx
    cmp rax,1048576
    ja .unsupported
    mov qword [rbp-200],0
    mov [rbp-176],rcx            ; bounded raw slice end
    add rsi,15
    mov [rbp-72],rsi
    ; Check every trailing SDS chunk length and validate tags grammar
    ; without opening anything named inside it.
    mov rbx,rcx
.chunk:
    cmp rbx,r13
    je .wrapperdone
    inc qword [rbp-200]
    cmp qword [rbp-200],4096
    ja .unsupported
    lea rax,[rbx+8]
    cmp rax,r13
    ja .bad
    mov ecx,[rbx+4]
    lea rdx,[rax+rcx]
    cmp rdx,r13
    ja .bad
    mov [rbp-192],rdx
    cmp dword [rbx],'tags'
    jne .chunknext
    mov rcx,rax
    call .tags
    cmp eax,1
    jne .done
.chunknext:
    mov rbx,[rbp-192]
    jmp .chunk
.wrapperdone:
    mov rsi,[rbp-72]
    mov r13,[rbp-176]
.raw:
    mov rax,0x7200302e36474c54
    cmp [rsi],rax
    je VnTlg6
    mov rax,0x7200302e35474c54   ; TLG5.0 NUL r
    cmp [rsi],rax
    jne .unsupported
    cmp word [rsi+8],'aw'
    jne .unsupported
    cmp byte [rsi+10],0x1a
    jne .unsupported
    mov rax,r13
    sub rax,rsi
    cmp rax,24
    jb .bad
    movzx eax,byte [rsi+11]
    cmp eax,3
    jb .unsupported
    cmp eax,4
    ja .unsupported
    mov [rbp-80],rax
    mov r14d,[rsi+12]
    mov r15d,[rsi+16]
    mov eax,[rsi+20]
    test eax,eax
    jz .bad
    cmp eax,32768
    ja .bad
    mov [rbp-96],rax
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov eax,r15d
    dec eax
    xor edx,edx
    div dword [rbp-96]
    inc eax
    mov [rbp-112],rax
    lea rdx,[rsi+24]
    mov [rbp-104],rdx
    lea rbx,[rdx+rax*4]
    cmp rbx,r13
    ja .bad
    mov rax,[rbp-96]
    cmp rax,r15
    cmova rax,r15
    imul rax,r14
    imul rax,[rbp-80]
    add rax,4096
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    mov rdi,[r12+INF_WORKPTR]
    xor eax,eax
    mov ecx,512
    rep stosq
    mov qword [rbp-144],0        ; y
    mov qword [rbp-152],0        ; persistent LZSS ring write cursor
.block:
    mov rcx,[rbp-104]
    mov eax,[rcx]
    add rcx,4
    mov [rbp-104],rcx
    test eax,eax
    jz .bad
    lea rax,[rbx+rax]
    cmp rax,r13
    ja .bad
    mov [rbp-120],rax
    mov rax,r15
    sub rax,[rbp-144]
    cmp rax,[rbp-96]
    cmova rax,[rbp-96]
    mov [rbp-160],rax
    imul rax,r14
    mov [rbp-128],rax
    mov qword [rbp-168],0
.channel:
    lea rax,[rbx+5]
    cmp rax,[rbp-120]
    ja .bad
    movzx ecx,byte [rbx]
    mov edx,[rbx+1]
    add rbx,5
    lea r10,[rbx+rdx]
    cmp r10,[rbp-120]
    ja .bad
    mov rdi,[r12+INF_WORKPTR]
    add rdi,4096
    mov rax,[rbp-168]
    imul rax,[rbp-128]
    add rdi,rax
    cmp ecx,0
    je .compressed
    cmp ecx,1
    jne .unsupported
    cmp rdx,[rbp-128]
    jne .bad
    mov rcx,rdx
    mov rsi,rbx
    rep movsb
    mov rbx,rsi
    jmp .channelnext
.compressed:
    test edx,edx
    jz .bad
    call .slide
    test eax,eax
    jz .bad
.channelnext:
    inc qword [rbp-168]
    mov rax,[rbp-168]
    cmp rax,[rbp-80]
    jb .channel
    cmp rbx,[rbp-120]
    jne .bad
    ; inverse chroma decorrelation and 2D delta; packed byte sums
    ; modulo 256 with VEX paddb, previous output row already initialized.
    mov rsi,[r12+INF_WORKPTR]
    add rsi,4096
    mov r10,[rbp-128]
    mov rax,[rbp-144]
    imul rax,r14
    mov rdi,[r12+INF_OUTPTR]
    lea rdi,[rdi+rax*4]
    xor r11d,r11d
.row:
    vpxor xmm4,xmm4,xmm4
    xor r9d,r9d
.pixel:
    movzx ecx,byte [rsi+r11]
    lea rdx,[rsi+r10]
    movzx r8d,byte [rdx+r11]
    add ecx,r8d
    and ecx,255
    mov eax,r8d
    shl eax,8
    or eax,ecx
    add rdx,r10
    movzx ecx,byte [rdx+r11]
    add ecx,r8d
    and ecx,255
    shl ecx,16
    or eax,ecx
    cmp qword [rbp-80],4
    jne .delta
    add rdx,r10
    movzx ecx,byte [rdx+r11]
    shl ecx,24
    or eax,ecx
.delta:
    vmovd xmm0,eax
    vpaddb xmm4,xmm4,xmm0
    vmovdqa xmm0,xmm4
    cmp qword [rbp-144],0
    je .pixstore
    mov rax,r14
    shl rax,2
    mov rdx,rdi
    sub rdx,rax
    vmovd xmm1,[rdx]
    vpaddb xmm0,xmm0,xmm1
.pixstore:
    vmovd eax,xmm0
    cmp qword [rbp-80],3
    je .opaque
    cmp qword [rbp-136],0
    je .store
.opaque:
    or eax,0xff000000
.store:
    stosd
    inc r11
    inc r9d
    cmp r9d,r14d
    jb .pixel
    inc qword [rbp-144]
    dec qword [rbp-160]
    jnz .row
    dec qword [rbp-112]
    jnz .block
    cmp rbx,r13
    jne .bad
    cmp [rbp-144],r15
    jne .bad
    jmp DecodeVnNative.ok
.unsupported:
    jmp DecodeVnNative.unsupported
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
; Modified LZSS (TLG5): flag=1 match, 12-bit offset, length nibble
; 3..17 or 18+byte. Persist dictionary ONLY for compressed channel.
; rbx input, r10 exact compressed end, rdi output plane, ring work.
.slide:
    mov rsi,[r12+INF_WORKPTR]
    mov r8,[rbp-152]
    mov r11,rdi
    add r11,[rbp-128]
    xor r9d,r9d
.slidectl:
    cmp rdi,r11
    je .slideend
    test r9d,0x100
    jnz .slidebit
    cmp rbx,r10
    jae .slidebad
    movzx r9d,byte [rbx]
    inc rbx
    or r9d,0xff00
.slidebit:
    test r9d,1
    jnz .slidematch
    cmp rbx,r10
    jae .slidebad
    mov al,[rbx]
    inc rbx
    stosb
    mov [rsi+r8],al
    inc r8d
    and r8d,4095
    shr r9d,1
    jmp .slidectl
.slidematch:
    lea rax,[rbx+2]
    cmp rax,r10
    ja .slidebad
    movzx edx,word [rbx]
    add rbx,2
    mov ecx,edx
    shr ecx,12
    add ecx,3
    and edx,4095
    cmp ecx,18
    jne .slidecount
    cmp rbx,r10
    jae .slidebad
    movzx eax,byte [rbx]
    inc rbx
    add ecx,eax
.slidecount:
    lea rax,[rdi+rcx]
    cmp rax,r11
    ja .slidebad
.slidecopy:
    mov al,[rsi+rdx]
    stosb
    mov [rsi+r8],al
    inc edx
    and edx,4095
    inc r8d
    and r8d,4095
    dec ecx
    jnz .slidecopy
    shr r9d,1
    jmp .slidectl
.slideend:
    cmp rbx,r10
    jne .slidebad
    mov [rbp-152],r8
    mov eax,1
    ret
.slidebad:
    xor eax,eax
    ret
; SDS tags: decimal-length:name=decimal-length:value, sequence.
; Unknown tags are inert; only mode=alpha/opaque interpreted. No names
; become paths. Additive/unknown alpha modes explicitly refused.
.tags:
    cmp rcx,rdx
    je .tagsok
    call .taglength
    jc .tagsbad
    mov r8,rcx
    mov r9,rax
    add rcx,rax
    cmp rcx,rdx
    jae .tagsbad
    cmp byte [rcx],'='
    jne .tagsbad
    inc rcx
    call .taglength
    jc .tagsbad
    mov r11,rcx
    add rcx,rax
    cmp rcx,rdx
    jae .tagsbad
    cmp byte [rcx],','
    jne .tagsbad
    inc rcx
    cmp r9,4
    jne .tags
    cmp dword [r8],'mode'
    jne .tags
    cmp qword [rbp-184],0
    jne .tagsbad
    mov qword [rbp-184],1
    cmp rax,5
    jne .tagopaque
    cmp dword [r11],'alph'
    jne .tagsunsupported
    cmp byte [r11+4],'a'
    jne .tagsunsupported
    jmp .tags
.tagopaque:
    cmp rax,6
    jne .tagsunsupported
    cmp dword [r11],'opaq'
    jne .tagsunsupported
    cmp word [r11+4],'ue'
    jne .tagsunsupported
    mov qword [rbp-136],1
    jmp .tags
.tagsok:
    mov eax,1
    ret
.tagsbad:
    xor eax,eax
    ret
.tagsunsupported:
    mov eax,4
    ret
; Bounded decimal number followed by colon, advance rcx.
.taglength:
    xor eax,eax
    xor r10d,r10d
.digit:
    cmp rcx,rdx
    jae .taglenbad
    movzx esi,byte [rcx]
    cmp esi,':'
    je .tagcolon
    sub esi,'0'
    cmp esi,9
    ja .taglenbad
    inc rcx
    inc r10d
    cmp r10d,8
    ja .taglenbad
    imul eax,10
    add eax,esi
    jmp .digit
.tagcolon:
    test r10d,r10d
    jz .taglenbad
    inc rcx
    mov r10,rdx
    sub r10,rcx
    cmp rax,r10
    ja .taglenbad
    clc
    ret
.taglenbad:
    stc
    ret

%include "vn_tlg6.inc"
