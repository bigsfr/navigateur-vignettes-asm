; Modern native texture thumbnails. Win64 decode ABI, straight BGRA.
section .text
DecodeModernTexture:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp rdx,4
    jb .bad
    cmp dword [rcx],0x5ca1ab13
    je .astc
    cmp dword [rcx],'icns'
    je .icon
    cmp dword [rcx],0x03525650
    je .pvr
    cmp rdx,12
    jb .bad
    mov rax,0xbb30322058544bab
    cmp [rcx],rax
    je .ktx2
    cmp rdx,68
    jb .bad
    mov rax,0xbb31312058544bab
    cmp [rcx],rax
    jne .bad
    cmp dword [rcx+8],0x0a1a0a0d
    jne .bad
    cmp dword [rcx+12],0x04030201
    jne .bad
    cmp dword [rcx+16],0x1401 ; GL_UNSIGNED_BYTE
    jne .bad
    cmp dword [rcx+20],1
    jne .bad
    cmp dword [rcx+32],0x1908 ; base RGBA
    jne .bad
    cmp dword [rcx+28],0x8058 ; RGBA8
    jne .bad
    cmp qword [rcx+44],0 ; no z or array
    jne .bad
    cmp dword [rcx+52],1
    jne .bad
    cmp dword [rcx+56],1
    jne .bad
    cmp dword [rcx+60],0 ; reject metadata (orientation, swizzle...)
    jne .bad
    mov r10d,[rcx+36]
    mov r11d,[rcx+40]
    mov eax,[rcx+64]
    sub rdx,68
    cmp rdx,rax
    jne .bad
    mov eax,[rcx+24]
    add rcx,68
    cmp eax,0x1908
    je .rgba
    cmp eax,0x80e1
    je .bgra
    jmp .bad
.ktx2:
    ; Canonical 2D 1-level, tightly packed 104-byte header/index + 92-byte
    ; basic DFD. Other valid layouts are explicitly unsupported in this subset.
    cmp rdx,196
    jb .bad
    cmp dword [rcx+8],0x0a1a0a0d
    jne .bad
    cmp dword [rcx+16],1
    jne .bad
    cmp qword [rcx+28],0 ; depth/layers
    jne .bad
    cmp dword [rcx+36],1
    jne .bad
    cmp dword [rcx+40],1
    jne .bad
    cmp dword [rcx+44],0
    jne .bad
    cmp dword [rcx+48],104
    jne .bad
    cmp dword [rcx+52],92
    jne .bad
    cmp qword [rcx+56],0 ; no K/V metadata
    jne .bad
    cmp qword [rcx+64],0 ; no supercompression global data
    jne .bad
    cmp qword [rcx+72],0
    jne .bad
    cmp qword [rcx+80],196
    jne .bad
    sub rdx,196
    cmp qword [rcx+88],rdx
    jne .bad
    cmp qword [rcx+96],rdx
    jne .bad
    cmp dword [rcx+104],92
    jne .bad
    cmp dword [rcx+108],0 ; Khronos basic descriptor
    jne .bad
    cmp dword [rcx+112],0x00580002 ; block 88, version 2
    jne .bad
    cmp dword [rcx+116],0x00010101 ; straight, linear, BT.709, RGBSDA
    jne .bad
    cmp dword [rcx+120],0
    jne .bad
    cmp dword [rcx+124],4 ; bytesPlane[0]
    jne .bad
    cmp dword [rcx+128],0
    jne .bad
    mov r10d,[rcx+20]
    mov r11d,[rcx+24]
    cmp dword [rcx+12],37 ; VK_FORMAT_R8G8B8A8_UNORM
    je .dfdrgba
    cmp dword [rcx+12],44 ; VK_FORMAT_B8G8R8A8_UNORM
    jne .bad
    cmp dword [rcx+132],0x02070000
    jne .bad
    cmp dword [rcx+164],0x00070010
    jne .bad
    mov dword [rbp-40],0
    jmp .dfdcommon
.dfdrgba:
    cmp dword [rcx+132],0x00070000
    jne .bad
    cmp dword [rcx+164],0x02070010
    jne .bad
    mov dword [rbp-40],1
.dfdcommon:
    cmp dword [rcx+148],0x01070008
    jne .bad
    cmp dword [rcx+180],0x0f070018
    jne .bad
%assign __v76sample 0
%rep 4
    cmp qword [rcx+136+16*__v76sample],0
    jne .bad
    cmp dword [rcx+144+16*__v76sample],255
    jne .bad
%assign __v76sample __v76sample+1
%endrep
%undef __v76sample
    add rcx,196
    jmp .raw
.pvr:
    cmp rdx,52
    jb .bad
    cmp dword [rcx+4],0 ; no premultiplication
    jne .bad
    cmp dword [rcx+12],0x08080808
    jne .bad
    cmp dword [rcx+16],1 ; linear or sRGB
    ja .bad
    cmp dword [rcx+20],0 ; unsigned byte normalized
    jne .bad
    cmp dword [rcx+32],1
    jne .bad
    cmp dword [rcx+36],1
    jne .bad
    cmp dword [rcx+40],1
    jne .bad
    cmp dword [rcx+44],1
    jne .bad
    cmp dword [rcx+48],0 ; no orientation or other metadata
    jne .bad
    mov r10d,[rcx+28]
    mov r11d,[rcx+24]
    mov eax,[rcx+8]
    sub rdx,52
    add rcx,52
    cmp eax,'rgba'
    je .rgba
    cmp eax,'bgra'
    jne .bad
.bgra:
    mov dword [rbp-40],0
    jmp .raw
.rgba:
    mov dword [rbp-40],1
.raw:
    test r10d,r10d
    jz .bad
    test r11d,r11d
    jz .bad
    cmp r10d,262144
    ja .bad
    cmp r11d,262144
    ja .bad
    mov eax,r10d
    imul rax,r11
    cmp rax,67108864
    ja .bad
    mov [rbp-48],rax
    shl rax,2
    cmp rax,rdx
    jne .bad
    mov [r9+INF_SRCW],r10d
    mov [r9+INF_OUTW],r10d
    mov [r9+INF_SRCH],r11d
    mov [r9+INF_OUTH],r11d
    mov dword [r9+INF_SCALE],1
    mov dword [r9+INF_FMT],'t'
    cmp [r9+INF_OUTCAP],rax
    jb .capacity
    cmp qword [r9+INF_OUTPTR],0
    je .capacity
    mov [rbp-56],rcx
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-32]
    mov rdx,[rbp-48]
    call BudgetCharge
    test eax,eax
    jz .bad
    mov rcx,[rbp-56]
    mov r9,[rbp-32]
    mov rdx,[r9+INF_OUTPTR]
    mov r10,[rbp-48]
    cmp dword [rbp-40],0
    je .copy
.swap:
    mov eax,[rcx]
    bswap eax
    ror eax,8
    mov [rdx],eax
    add rcx,4
    add rdx,4
    dec r10
    jnz .swap
    jmp .ok
.copy:
    mov eax,[rcx]
    mov [rdx],eax
    add rcx,4
    add rdx,4
    dec r10
    jnz .copy
.ok:
    mov eax,1
    leave
    ret
.capacity:
    mov dword [r9+INF_DETAIL],16
    mov eax,2
    leave
    ret
.astc:
    ; Single documented ASTC LDR mode: UNORM16 constant-color, unrestricted
    ; 2D void extent only. No fallback color for any other encoding.
    cmp rdx,16
    jb .bad
    cmp byte [rcx+6],1
    jne .bad
    mov eax,[rcx+12]
    shr eax,8
    cmp eax,1
    jne .bad
    movzx eax,word [rcx+4]
    lea r8,[rel ModernAstcShapes]
    xor r10d,r10d
.shape:
    cmp ax,[r8+r10*2]
    je .shapeok
    inc r10d
    cmp r10d,14
    jb .shape
    jmp .bad
.shapeok:
    movzx eax,byte [rcx+4]
    mov [rbp-40],eax ; footprint width
    movzx eax,byte [rcx+5]
    mov [rbp-44],eax ; footprint height
    mov eax,[rcx+7]
    and eax,0xffffff
    test eax,eax
    jz .bad
    cmp eax,262144
    ja .bad
    mov [rbp-48],eax
    mov r10d,[rcx+10]
    and r10d,0xffffff
    test r10d,r10d
    jz .bad
    cmp r10d,262144
    ja .bad
    mov [rbp-52],r10d
    imul rax,r10
    cmp rax,67108864
    ja .bad
    mov [rbp-64],rax
    mov eax,[rbp-48]
    add eax,[rbp-40]
    dec eax
    xor edx,edx
    div dword [rbp-40]
    mov [rbp-68],eax
    mov eax,[rbp-52]
    add eax,[rbp-44]
    dec eax
    xor edx,edx
    div dword [rbp-44]
    mov edx,[rbp-68]
    imul rax,rdx
    shl rax,4
    add rax,16
    cmp rax,[rbp-16]
    jne .bad
    mov eax,[rbp-48]
    mov [r9+INF_SRCW],eax
    mov [r9+INF_OUTW],eax
    mov eax,[rbp-52]
    mov [r9+INF_SRCH],eax
    mov [r9+INF_OUTH],eax
    mov dword [r9+INF_SCALE],1
    mov dword [r9+INF_FMT],'t'
    mov rax,[rbp-64]
    shl rax,2
    cmp [r9+INF_OUTCAP],rax
    jb .capacity
    cmp qword [r9+INF_OUTPTR],0
    je .capacity
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-32]
    mov rdx,[rbp-64]
    call BudgetCharge
    test eax,eax
    jz .bad
    mov r8,[rbp-8]
    add r8,16
    mov r9,[rbp-32]
    mov r9,[r9+INF_OUTPTR]
    xor r11d,r11d ; block origin y
.blockrow:
    xor r10d,r10d ; block origin x
.block:
    cmp qword [r8],-516 ; FC FD FF FF FF FF FF FF = UINT64_MAX - 515
    jne .bad
    ; UNORM8 output: replicated component bytes only, exact at this precision.
    mov rax,[r8+8]
    mov rcx,rax
    shr rcx,8
    xor rcx,rax
    mov rdx,0x00ff00ff00ff00ff
    test rcx,rdx
    jnz .bad
    movzx eax,byte [r8+14]
    shl eax,8
    mov al,[r8+8]
    shl eax,8
    mov al,[r8+10]
    shl eax,8
    mov al,[r8+12]
    mov [rbp-72],eax
    mov ecx,[rbp-48]
    sub ecx,r10d
    cmp ecx,[rbp-40]
    cmova ecx,[rbp-40]
    mov edx,[rbp-52]
    sub edx,r11d
    cmp edx,[rbp-44]
    cmova edx,[rbp-44]
    mov eax,r11d
    imul eax,[rbp-48]
    add eax,r10d
    lea rax,[r9+rax*4]
.fillrow:
    mov [rbp-76],edx
    xor edx,edx
.fill:
    mov [rbp-80],ecx
    mov ecx,[rbp-72]
    mov [rax+rdx*4],ecx
    mov ecx,[rbp-80]
    inc edx
    cmp edx,ecx
    jb .fill
    mov edx,[rbp-48]
    lea rax,[rax+rdx*4]
    mov edx,[rbp-76]
    dec edx
    jnz .fillrow
    add r8,16
    add r10d,[rbp-40]
    cmp r10d,[rbp-48]
    jb .block
    add r11d,[rbp-44]
    cmp r11d,[rbp-52]
    jb .blockrow
    jmp .ok
.icon:
    cmp rdx,8
    jb .bad
    mov eax,[rcx+4]
    bswap eax
    cmp rax,rdx
    jne .bad
    add rcx,8
    sub rdx,8
    xor r10d,r10d ; chosen width
    mov qword [rbp-64],0
    mov dword [rbp-72],4096 ; cap chunk count
.next:
    test rdx,rdx
    jz .endicon
    dec dword [rbp-72]
    js .bad
    cmp rdx,8
    jb .bad
    mov eax,[rcx+4]
    bswap eax
    cmp eax,8
    jb .bad
    cmp rax,rdx
    ja .bad
    cmp eax,41 ; chunk hdr + PNG signature + IHDR
    jb .skip
    mov r8,0x0a1a0a0d474e5089
    cmp [rcx+8],r8
    jne .skip
    mov r8d,[rcx]
    mov r11d,16
    cmp r8d,'icp4'
    je .candidate
    mov r11d,32
    cmp r8d,'icp5'
    je .candidate
    cmp r8d,'ic11'
    je .candidate
    mov r11d,64
    cmp r8d,'icp6'
    je .candidate
    cmp r8d,'ic12'
    je .candidate
    mov r11d,128
    cmp r8d,'ic07'
    je .candidate
    mov r11d,256
    cmp r8d,'ic08'
    je .candidate
    cmp r8d,'ic13'
    je .candidate
    mov r11d,512
    cmp r8d,'ic09'
    je .candidate
    cmp r8d,'ic14'
    je .candidate
    mov r11d,1024
    cmp r8d,'ic10'
    jne .skip
.candidate:
    cmp dword [rcx+16],0x0d000000
    jne .bad
    cmp dword [rcx+20],'IHDR'
    jne .bad
    mov r8d,[rcx+24]
    bswap r8d
    cmp r8d,r11d
    jne .bad
    mov r8d,[rcx+28]
    bswap r8d
    cmp r8d,r11d
    jne .bad
    ; choose smallest >= desired size, otherwise largest below it
    test r10d,r10d
    jz .choose
    cmp r10d,[rbp-24]
    jb .below
    cmp r11d,[rbp-24]
    jb .skip
    cmp r11d,r10d
    jae .skip
    jmp .choose
.below:
    cmp r11d,r10d
    jbe .skip
.choose:
    mov r10d,r11d
    lea r8,[rcx+8]
    mov [rbp-64],r8
    lea r8,[rax-8]
    mov [rbp-80],r8
.skip:
    add rcx,rax
    sub rdx,rax
    jmp .next
.endicon:
    mov rcx,[rbp-64]
    test rcx,rcx
    jz .bad
    mov rdx,[rbp-80]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    leave
    jmp DecodePngNative
.bad:
    xor eax,eax
    leave
    ret

section .rdata align=2
ModernAstcShapes: db 4,4,5,4,5,5,6,5,6,6,8,5,8,6,8,8,10,5,10,6,10,8,10,10,12,10,12,12
section .text
