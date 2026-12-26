; Native BC7 single-subset modes 4, 5, 6 (DXGI BC7_UNORM/UNORM_SRGB).
; Win64: rcx readable 16 bytes, rdx writable 64 bytes BGRA.
; Mode 0-3, 7 and reserved 8 are unsupported and return zero.
; No partition tables, no reading beyond the 128-bit block.
section .text
DecodeBc7SingleBlock:
    push rbp
    mov rbp,rsp
    sub rsp,224
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    movzx eax,byte [rcx]
    tzcnt eax,eax
    cmp eax,4
    jb .fail
    cmp eax,6
    ja .fail
    mov [rbp-20],eax ; mode
    inc eax
    mov [rbp-24],eax ; bit position
    mov dword [rbp-28],0 ; rotation
    mov dword [rbp-32],0 ; index selector
    mov dword [rbp-36],7 ; RGB precision
    mov dword [rbp-40],7 ; alpha precision
    mov dword [rbp-44],4 ; index stream width primary
    mov dword [rbp-48],0 ; secondary
    cmp dword [rbp-20],6
    je .endpoints
    mov ecx,2
    call .bits
    mov [rbp-28],eax
    mov dword [rbp-44],2
    mov dword [rbp-48],2
    mov dword [rbp-40],8
    cmp dword [rbp-20],5
    je .endpoints
    mov dword [rbp-36],5
    mov dword [rbp-40],6
    mov dword [rbp-48],3
    mov ecx,1
    call .bits
    mov [rbp-32],eax
.endpoints:
    mov dword [rbp-52],0
.endloop:
    mov ecx,[rbp-36]
    cmp dword [rbp-52],6
    jb .getend
    mov ecx,[rbp-40]
.getend:
    call .bits
    mov edx,[rbp-52]
    mov [rbp+rdx-64],al ; 8 channel-major bytes R0 R1 G0 G1 B0 B1 A0 A1
    inc dword [rbp-52]
    cmp dword [rbp-52],8
    jb .endloop
    cmp dword [rbp-20],6
    jne .expand
    mov ecx,1
    call .bits
    mov [rbp-68],eax
    mov ecx,1
    call .bits
    mov [rbp-72],eax
    xor edx,edx
.pbits:
    movzx eax,byte [rbp+rdx-64]
    shl eax,1
    test edx,1
    jnz .podd
    or eax,[rbp-68]
    jmp .pstore
.podd:
    or eax,[rbp-72]
.pstore:
    mov [rbp+rdx-64],al
    inc edx
    cmp edx,8
    jb .pbits
    jmp .indices
.expand:
    xor edx,edx
.exploop:
    mov ecx,[rbp-36]
    cmp edx,6
    jb .expwidth
    mov ecx,[rbp-40]
.expwidth:
    cmp ecx,8
    je .expnext
    movzx eax,byte [rbp+rdx-64]
    mov r8d,eax
    mov r9d,ecx
    neg ecx
    add ecx,8
    shl eax,cl
    lea ecx,[r9*2-8]
    shr r8d,cl
    or eax,r8d
    mov [rbp+rdx-64],al
.expnext:
    inc edx
    cmp edx,8
    jb .exploop
.indices:
    mov eax,[rbp-44]
    mov [rbp-76],eax
    lea rax,[rbp-96]
    mov [rbp-120],rax
    call .indexstream
    cmp dword [rbp-48],0
    je .pixelstart
    mov eax,[rbp-48]
    mov [rbp-76],eax
    lea rax,[rbp-112]
    mov [rbp-120],rax
    call .indexstream
.pixelstart:
    cmp dword [rbp-24],128
    jne .fail
    ; Mode 6: single weight stream and no rotation. Four BGRA pixels in parallel.
    cmp dword [rbp-20],6
    jne .scalarpixels
    vmovq xmm0,[rbp-64]
    vpshufb xmm0,xmm0,[rel Bc7EndpointShuffle]
    vpbroadcastq ymm0,xmm0
    vmovdqu ymm3,[rel Bc7IndexShuffle]
    mov eax,0x01ff01ff
    vmovd xmm4,eax
    vpbroadcastd ymm4,xmm4
    mov eax,0x00400040
    vmovd xmm5,eax
    vpbroadcastd ymm5,xmm5
    mov eax,0x00200020
    vmovd xmm2,eax
    vpbroadcastd ymm2,xmm2
    xor ecx,ecx
    mov rdx,[rbp-16]
.vectorpixels:
    vpbroadcastd ymm1,[rbp+rcx-96]
    vpshufb ymm1,ymm1,ymm3
    vpsignb ymm1,ymm1,ymm4
    vpaddb ymm1,ymm1,ymm5
    vpmaddubsw ymm1,ymm0,ymm1
    vpaddw ymm1,ymm1,ymm2
    vpsrlw ymm1,ymm1,6
    vpackuswb ymm1,ymm1,ymm1
    vpermq ymm1,ymm1,0xd8
    vmovdqu [rdx+rcx*4],xmm1
    add ecx,4
    cmp ecx,16
    jb .vectorpixels
    vzeroupper
    mov eax,1
    leave
    ret
.scalarpixels:
    mov dword [rbp-124],0
.pixel:
    mov eax,[rbp-124]
    movzx r8d,byte [rbp+rax-96] ; primary weight
    mov r9d,r8d
    cmp dword [rbp-48],0
    je .weights
    movzx r9d,byte [rbp+rax-112] ; secondary
    cmp dword [rbp-32],0
    je .weights
    xchg r8d,r9d
.weights:
    xor edx,edx ; channel index
.channel:
    mov ecx,r8d
    cmp edx,3
    jne .interpolate
    mov ecx,r9d
.interpolate:
    movzx eax,byte [rbp+rdx*2-64]
    movzx r10d,byte [rbp+rdx*2-63]
    sub r10d,eax
    imul r10d,ecx
    shl eax,6
    lea eax,[rax+r10+32]
    shr eax,6
    mov [rbp+rdx-136],al ; RGBA pixel
    inc edx
    cmp edx,4
    jb .channel
    mov ecx,[rbp-28]
    test ecx,ecx
    jz .storepixel
    mov al,[rbp+rcx-137] ; rotation 1=R, 2=G, 3=B
    xchg al,[rbp-133]
    mov [rbp+rcx-137],al
.storepixel:
    mov eax,[rbp-136]
    bswap eax
    ror eax,8
    mov rcx,[rbp-16]
    mov edx,[rbp-124]
    mov [rcx+rdx*4],eax
    inc dword [rbp-124]
    cmp dword [rbp-124],16
    jb .pixel
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret
; Stream: one anchor index with implicit zero MSB, then 15 full indices.
; Store interpolation weights directly, rather than decode them on each channel.
.indexstream:
    mov dword [rbp-52],0
.idxloop:
    mov ecx,[rbp-76]
    cmp dword [rbp-52],0
    jne .idxget
    dec ecx
.idxget:
    call .bits
    mov ecx,[rbp-76]
    shl ecx,4
    add eax,ecx
    lea rcx,[rel Bc7WeightTable]
    mov al,[rcx+rax]
    mov rcx,[rbp-120]
    mov edx,[rbp-52]
    mov [rcx+rdx],al
    inc dword [rbp-52]
    cmp dword [rbp-52],16
    jb .idxloop
    ret
; Internal reader of up to 8 bits, least-significant-first. Read one byte
; at the last input byte to avoid even a speculative 16-bit overread.
.bits:
    mov edx,[rbp-24]
    mov r10,[rbp-8]
    mov eax,edx
    shr eax,3
    cmp eax,15
    je .onebyte
    movzx eax,word [r10+rax]
    jmp .mask
.onebyte:
    movzx eax,byte [r10+rax]
.mask:
    mov r11d,ecx
    mov ecx,edx
    and ecx,7
    shr eax,cl
    mov ecx,r11d
    mov edx,1
    shl edx,cl
    dec edx
    and eax,edx
    add [rbp-24],ecx
    ret

section .rdata align=16
Bc7EndpointShuffle: db 4,5,2,3,0,1,6,7,128,128,128,128,128,128,128,128
Bc7IndexShuffle:
    times 8 db 0
    times 8 db 1
    times 8 db 2
    times 8 db 3
Bc7WeightTable:
    times 32 db 0
    db 0,21,43,64
    times 12 db 0
    db 0,9,18,27,37,46,55,64
    times 8 db 0
    db 0,4,9,13,17,21,26,30,34,38,43,47,51,55,60,64
section .text
