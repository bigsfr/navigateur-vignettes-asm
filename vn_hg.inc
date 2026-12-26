; Native CatSystem HG2 / HG3 common sparse zlib, gamma run lengths,
; 2-bit planes and delta. Original NASM implementation from documented
; format facts: GARbro ImageHG2/ImageHG3 and TriggersTools HG-X spec.
; Same Win64 ABI/frame as DecodeVnNative. No related file access.
DecodeVnHgNative:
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
    mov dword [r12+INF_DETAIL],80+(9<<8)
    cmp rdx,48
    jb .bad
    cmp rdx,0x7fffffff
    ja .bad
    lea r13,[rsi+rdx]
    cmp dword [rsi+4],12
    jne .unsupported
    mov qword [rbp-72],0        ; old depth
    mov qword [rbp-80],0        ; format/flip flag
    mov qword [rbp-208],2       ; alpha usage unknown (old HG2)
    cmp dword [rsi],'HG-2'
    je .hg2
    cmp dword [rsi],'HG-3'
    je .hg3
    jmp .unsupported
.hg2:
    mov eax,[rsi+8]
    cmp eax,0x10
    je .hg2old
    cmp eax,0x20
    je .hg220
    cmp eax,0x25
    jne .unsupported
    mov ecx,88
    mov edx,40
    jmp .hg2new
.hg220:
    mov ecx,80
    mov edx,32
.hg2new:
    cmp rcx,[rbp-64]
    ja .bad
    cmp [rsi+48],edx
    jne .unsupported
    cmp dword [rsi+76],0       ; next frame unsupported
    jne .unsupported
    mov eax,[rsi+72]
    cmp eax,1
    ja .unsupported
    mov [rbp-208],rax
    mov qword [rbp-80],1       ; bottom-up
    jmp .hg2common
.hg2old:
    mov ecx,48
    movzx eax,word [rsi+22]
    cmp eax,8
    ja .unsupported
    mov [rbp-72],rax
.hg2common:
    mov r14d,[rsi+12]
    mov r15d,[rsi+16]
    movzx eax,word [rsi+20]
    mov [rbp-96],rax           ; BPP
    lea rax,[rsi+rcx]
    mov [rbp-104],rax          ; compressed data start
    lea rbx,[rsi+32]          ; four length fields
    jmp .lengths
.hg3:
    mov dword [r12+INF_DETAIL],80+(10<<8)
    cmp qword [rbp-64],116
    jb .bad
    cmp dword [rsi+8],0x300
    jne .unsupported
    ; Walk frame and tag headers only. Bound the first image to frame 0.
    lea r8,[rsi+12]
    mov r9,r13
    mov ecx,4096
    mov r11d,65536
.hgchain:
    lea rdx,[r8+24]
    cmp rdx,r9
    ja .bad
    mov eax,[r8]
    mov r10,r9
    test eax,eax
    jz .hgchainend
    lea r10,[r8+rax]
    cmp r10,r9
    jae .bad
.hgchainend:
    cmp rdx,r10
    ja .bad
    cmp ecx,4096
    jne .hgchaintags
    mov r13,r10
.hgchaintags:
    lea rax,[r8+8]
.hgtag:
    dec r11d
    jz .unsupported
    lea rdx,[rax+16]
    cmp rdx,r10
    ja .bad
    mov ebx,[rax+12]
    add rdx,rbx
    cmp rdx,r10
    ja .bad
    mov ebx,[rax+8]
    test ebx,ebx
    jz .hgframetail
    add rax,rbx
    cmp rax,rdx
    jb .bad
    jmp .hgtag
.hgframetail:
    cmp rdx,r10
    jne .bad
    cmp r10,r9
    je .hgchainok
    mov r8,r10
    dec ecx
    jnz .hgchain
    jmp .unsupported
.hgchainok:
    mov rax,0x006f666e69647473 ; stdinfo NUL
    cmp [rsi+20],rax
    jne .unsupported
    cmp dword [rsi+28],56      ; next tag start = +56
    jne .unsupported
    cmp dword [rsi+32],40
    jne .unsupported
    mov r14d,[rsi+36]
    mov r15d,[rsi+40]
    mov eax,[rsi+44]
    mov [rbp-96],rax
    mov eax,[rsi+64]
    cmp eax,1
    ja .unsupported
    mov [rbp-208],rax
    lea rbx,[rsi+76]
    mov rax,0x0030303030676d69 ; img0000 NUL
    cmp [rbx],rax
    jne .unsupported
    cmp dword [rbx+16],0
    jne .unsupported
    cmp [rbx+20],r15d
    jne .unsupported
    mov ecx,[rbx+12]          ; declared payload len
    cmp ecx,24
    jb .bad
    mov eax,[rbx+24]
    add rax,24
    mov edx,[rbx+32]
    add rax,rdx
    cmp rax,rcx
    jne .bad
    lea rdx,[rbx+16+rcx]
    cmp rdx,r13
    ja .bad
    mov [rbp-192],rdx         ; compressed end
    mov eax,[rbx+8]
    test eax,eax
    jz .hg3final
    lea rax,[rbx+rax]
    cmp rax,rdx
    jne .unsupported        ; no ambiguous gap
    ; optional known 4-byte metadata tags, bounded and not interpreted
    mov qword [rbp-200],0
.hg3meta:
    inc qword [rbp-200]
    cmp qword [rbp-200],32
    ja .unsupported
    lea rcx,[rax+20]
    cmp rcx,r13
    ja .bad
    mov r10,0x0000657079747063 ; cptype
    cmp [rax],r10
    je .hg3metatype
    mov r10,0x0065646f6d676d69 ; imgmode
    cmp [rax],r10
    jne .unsupported
.hg3metatype:
    cmp dword [rax+12],4
    jne .unsupported
    mov ecx,[rax+8]
    test ecx,ecx
    jz .hg3metalast
    cmp ecx,20
    jne .unsupported
    add rax,20
    jmp .hg3meta
.hg3metalast:
    add rax,20
    cmp rax,r13
    jne .bad
    jmp .hg3lengths
.hg3final:
    cmp rdx,r13
    jne .bad
.hg3lengths:
    mov r13,[rbp-192]        ; exact data end before metadata
    mov qword [rbp-80],2     ; bottom-up HG3
    lea rax,[rbx+40]
    mov [rbp-104],rax
    add rbx,24
.lengths:
    cmp qword [rbp-96],24
    je .bppok
    cmp qword [rbp-96],32
    jne .unsupported
.bppok:
    shr qword [rbp-96],3       ; bytes/pixel
    mov eax,[rbx]
    cmp eax,6
    jb .bad
    mov [rbp-112],rax         ; packed data length
    mov eax,[rbx+4]
    mov [rbp-120],rax         ; raw nonzero byte count (may be 0)
    mov eax,[rbx+8]
    cmp eax,6
    jb .bad
    mov [rbp-128],rax         ; packed ctl length
    mov eax,[rbx+12]
    test eax,eax
    jz .bad
    mov [rbp-136],rax         ; raw ctl length
    mov rax,[rbp-104]
    add rax,[rbp-112]
    add rax,[rbp-128]
    cmp rax,r13
    jne .bad
    call DecodeVnNative.geometry
    cmp eax,1
    jne .done
    mov rax,r14
    imul rax,[rbp-96]
    mov [rbp-144],rax         ; tight stride
    add rax,3
    and rax,-4
    mov [rbp-152],rax         ; padded stride
    imul rax,r15
    mov [rbp-160],rax         ; max decoded bytes
    cmp [rbp-120],rax
    ja .bad
    lea rdx,[rax*2+16]
    cmp [rbp-136],rdx
    ja .bad
    lea rax,[rax*2+8192]
    add rax,[rbp-120]
    add rax,[rbp-136]
    call DecodeVnNative.workspace
    cmp eax,1
    jne .done
    call DecodeVnNative.budget
    test eax,eax
    jz .bad
    ; Layout: tables 8192, data, ctl, sparse planes, unpacked delta.
    mov r8,[r12+INF_WORKPTR]
    add r8,8192
    mov [rbp-168],r8
    mov rcx,[rbp-104]
    mov rdx,[rbp-112]
    mov r9,[rbp-120]
    call VnZlib
    test eax,eax
    jz .bad
    mov r8,[rbp-168]
    add r8,[rbp-120]
    mov [rbp-176],r8
    mov rcx,[rbp-104]
    add rcx,[rbp-112]
    mov rdx,[rbp-128]
    mov r9,[rbp-136]
    call VnZlib
    test eax,eax
    jz .bad
    ; read copy flag and Elias gamma total length from ctl bitstream
    mov rsi,[rbp-176]
    xor r8d,r8d
    mov r9,[rbp-136]
    shl r9,3
    call .bit
    jc .bad
    mov [rbp-184],rax
    call .gamma
    jc .bad
    cmp rax,[rbp-160]         ; prefer documented padded stride
    je .strideok
    mov rdx,[rbp-144]
    imul rdx,r15
    add rdx,3
    and rdx,-4
    cmp rax,rdx
    jne .bad
    mov rdx,[rbp-144]
    mov [rbp-152],rdx         ; unambiguous tight length
.strideok:
    mov [rbp-160],rax         ; actual sparse bytes
    mov rdi,[rbp-176]
    add rdi,[rbp-136]
    mov [rbp-192],rdi         ; sparse start
    mov r13,rdi
    add r13,rax
    mov rbx,[rbp-168]
.rle:
    cmp rdi,r13
    je .rleend
    call .gamma
    jc .bad
    mov rcx,rax
    lea rdx,[rdi+rcx]
    cmp rdx,r13
    ja .bad
    cmp qword [rbp-184],0
    je .zero
    mov rdx,rbx
    add rdx,rcx
    cmp rdx,[rbp-176]          ; data end == ctl start
    ja .bad
    mov rsi,rbx
    rep movsb
    mov rbx,rsi
    mov rsi,[rbp-176]          ; preserve bitstream base
    jmp .rlenext
.zero:
    xor eax,eax
    rep stosb
.rlenext:
    xor qword [rbp-184],1
    jmp .rle
.rleend:
    cmp rbx,[rbp-176]
    jne .bad
    mov rax,r9
    sub rax,r8
    cmp rax,7
    ja .bad
.padbits:
    cmp r8,r9
    je .unshuffle
    call .bit
    jc .bad
    test eax,eax
    jnz .bad
    jmp .padbits
.unshuffle:
    mov rsi,[rbp-192]
    mov r10,[rbp-160]
    lea rdi,[rsi+r10]
    mov [rbp-200],rdi          ; decoded delta buffer
    shr r10,2
    lea rbx,[rsi+r10]
    lea r8,[rbx+r10]
    lea r9,[r8+r10]
    xor r11d,r11d
    mov ecx,0x03030303
.plane:
    ; Each plane contributes 2 bits to four consecutive original bytes.
    ; BMI2 deposit makes each 2-bit slice independent.
    movzx eax,byte [rsi+r11]
    pdep eax,eax,ecx
    shl eax,6
    mov edx,eax
    movzx eax,byte [rbx+r11]
    pdep eax,eax,ecx
    shl eax,4
    or edx,eax
    movzx eax,byte [r8+r11]
    pdep eax,eax,ecx
    shl eax,2
    or edx,eax
    movzx eax,byte [r9+r11]
    pdep eax,eax,ecx
    or edx,eax
    mov eax,edx
    and eax,0x01010101
    imul eax,255
    shr edx,1
    and edx,0x7f7f7f7f
    xor eax,edx
    stosd
    inc r11
    cmp r11,r10
    jb .plane
    ; First row horizontal delta, then vertical addition per row.
    mov rsi,[rbp-200]
    mov r10,[rbp-152]
    mov rcx,[rbp-96]
    mov rdx,rsi
    sub rdx,rcx
.horiz:
    cmp rcx,r10
    jae .vertical
    mov al,[rdx+rcx]
    add [rsi+rcx],al
    inc rcx
    jmp .horiz
.vertical:
    mov r11d,1
    lea rdi,[rsi+r10]
.vrow:
    cmp r11d,r15d
    jae .convert
    xor ecx,ecx
.vec:
    lea rax,[rcx+32]
    cmp rax,r10
    ja .tail
    vmovdqu ymm0,[rdi+rcx]
    vpaddb ymm0,ymm0,[rsi+rcx]
    vmovdqu [rdi+rcx],ymm0
    add rcx,32
    jmp .vec
.tail:
    cmp rcx,r10
    jae .vnext
    mov al,[rsi+rcx]
    add [rdi+rcx],al
    inc rcx
    jmp .tail
.vnext:
    mov rsi,rdi
    add rdi,r10
    inc r11d
    jmp .vrow
.convert:
    mov rsi,[rbp-200]
    mov r10,[rbp-152]
    cmp qword [rbp-80],0
    je .forward
    mov eax,r15d
    dec eax
    imul rax,r10
    add rsi,rax
    neg r10
.forward:
    mov rdi,[r12+INF_OUTPTR]
    xor r11d,r11d
.crow:
    xor ecx,ecx
    mov rbx,rsi
.cpixel:
    cmp qword [rbp-96],4
    je .c32
    movzx eax,word [rbx]
    movzx edx,byte [rbx+2]
    shl edx,16
    or eax,edx
    or eax,0xff000000
    add rbx,3
    jmp .cstore
.c32:
    mov eax,[rbx]
    add rbx,4
    cmp qword [rbp-80],0
    je .invertold
    cmp qword [rbp-208],0
    jne .cstore
    mov edx,eax
    shr edx,24
    cmp edx,255
    jne .unsupported
    jmp .cstore
.invertold:
    xor eax,0xff000000      ; HG2 0x10 inverted alpha per reference
.cstore:
    stosd
    inc ecx
    cmp ecx,r14d
    jb .cpixel
    add rsi,r10
    inc r11d
    cmp r11d,r15d
    jb .crow
    ; Older HG2 sample depth 1..7 scale to full RGB. Alpha unaffected.
    mov ecx,[rbp-72]
    test ecx,ecx
    jz .ok
    cmp ecx,8
    je .ok
    mov r8d,1
    shl r8d,cl
    dec r8d
    mov rdi,[r12+INF_OUTPTR]
    mov r9,[rbp-88]
.depthpixel:
    xor r10d,r10d
.depthchannel:
    movzx eax,byte [rdi+r10]
    cmp eax,r8d
    ja .bad
    imul eax,255
    xor edx,edx
    div r8d
    mov [rdi+r10],al
    inc r10d
    cmp r10d,3
    jb .depthchannel
    add rdi,4
    dec r9
    jnz .depthpixel
.ok:
    jmp DecodeVnNative.ok
.unsupported:
    jmp DecodeVnNative.unsupported
.bad:
    jmp DecodeVnNative.bad
.done:
    jmp DecodeVnNative.done
; Read bounded bit, byte-based. r8 bit index, r9 bit cap, rsi base.
.bit:
    cmp r8,r9
    jae .bitbad
    mov rcx,r8
    shr rcx,3
    movzx eax,byte [rsi+rcx]
    mov ecx,r8d
    and ecx,7
    shr eax,cl
    and eax,1
    inc r8
    clc
    ret
.bitbad:
    stc
    ret
; Elias gamma: zeros before one, then n MSB-to-LSB payload bits.
.gamma:
    xor r10d,r10d
.gammahead:
    call .bit
    jc .gammabad
    test eax,eax
    jnz .gammatail
    inc r10d
    cmp r10d,31
    jae .gammabad
    jmp .gammahead
.gammatail:
    mov r11d,1
.gammapayload:
    test r10d,r10d
    jz .gammaok
    call .bit
    jc .gammabad
    shl r11d,1
    or r11d,eax
    dec r10d
    jmp .gammapayload
.gammaok:
    mov eax,r11d
    clc
    ret
.gammabad:
    stc
    ret
