; Modern native texture thumbnails. Win64 decode ABI, straight BGRA.
section .text
DecodeModernTexture:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov dword [rbp-96],0 ; original width only set for mipmapped KTX
    mov qword [rbp-112],0 ; selected level offset
    mov dword [rbp-156],0 ; block kind (0=uncompressed)
    mov dword [rbp-184],0 ; orientation: bit0 left, bit1 up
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
    cmp dword [rcx+20],1
    jne .bad
    cmp qword [rcx+44],0 ; no z or array
    jne .bad
    cmp dword [rcx+52],1
    jne .bad
    cmp dword [rcx+16],0 ; compressed
    je .k1compressed
    cmp dword [rcx+16],0x1401 ; GL_UNSIGNED_BYTE
    jne .bad
    cmp dword [rcx+28],0x8058 ; RGBA8
    je .k1rawformats
    cmp dword [rcx+28],0x8c43 ; SRGB8_ALPHA8
    jne .bad
.k1rawformats:
    cmp dword [rcx+32],0x1908 ; base RGBA
    jne .bad
    mov eax,[rcx+24]
    cmp eax,0x1908
    je .k1rgba
    cmp eax,0x80e1
    jne .bad
    mov dword [rbp-40],0
    jmp .k1mode
.k1rgba:
    mov dword [rbp-40],1
    jmp .k1mode
.k1compressed:
    cmp dword [rcx+24],0
    jne .bad
    cmp dword [rcx+56],0 ; compressed file must supply explicit level count
    je .bad
    mov eax,[rcx+28]
    mov edx,1
    cmp eax,0x83f1 ; DXT1 RGBA
    je .k1block
    cmp eax,0x8c4d ; DXT1 SRGB_ALPHA
    je .k1block
    mov edx,2
    cmp eax,0x83f2
    je .k1block
    cmp eax,0x8c4e
    je .k1block
    mov edx,3
    cmp eax,0x83f3
    je .k1block
    cmp eax,0x8c4f
    je .k1block
    mov edx,7
    cmp eax,0x8e8c ; BPTC RGBA
    je .k1block
    cmp eax,0x8e8d ; BPTC SRGB_ALPHA
    je .k1block
    mov edx,10
    cmp eax,0x83f0 ; RGB DXT1
    je .k1rgb
    cmp eax,0x8c4c ; SRGB DXT1, opaque
    je .k1rgb
    mov edx,4
    cmp eax,0x8dbb ; RED_RGTC1 UNORM
    je .k1red
    mov edx,8
    cmp eax,0x8dbc ; RED_RGTC1 SNORM
    je .k1red
    mov edx,5
    cmp eax,0x8dbd ; RG_RGTC2 UNORM
    je .k1rg
    mov edx,9
    cmp eax,0x8dbe ; RG_RGTC2 SNORM
    je .k1rg
    jmp .bad
.k1rgb:
    cmp dword [rcx+32],0x1907 ; GL_RGB
    jne .bad
    jmp .k1setblock
.k1rg:
    cmp dword [rcx+32],0x8227 ; GL_RG
    jne .bad
    jmp .k1setblock
.k1red:
    cmp dword [rcx+32],0x1903 ; GL_RED
    jne .bad
    jmp .k1setblock
.k1block:
    cmp dword [rcx+32],0x1908 ; RGBA
    jne .bad
.k1setblock:
    call .setblock
.k1mode:
    mov r10d,[rcx+36]
    mov r11d,[rcx+40]
    mov eax,[rcx+56]
    call .mipinit
    test eax,eax
    jz .bad
    mov edx,[rcx+60]
    cmp edx,1048576 ; metadata bounded to 1 MiB
    ja .bad
    mov rax,rdx
    add rax,64
    cmp rax,[rbp-16]
    ja .bad
    mov [rbp-240],rax
    cmp edx,0
    je .k1meta
    lea rcx,[rcx+64]
    mov r8d,1
    call .ktxkv
    test eax,eax
    jz .bad
    mov rcx,[rbp-8]
.k1meta:
    mov r8,[rbp-240]
.k1loop:
    ; Each imageSize and exact expected payload is checked, even if not selected.
    mov rdx,[rbp-16]
    sub rdx,r8
    jb .bad
    cmp rdx,4
    jb .bad
    call .mipbytes
    mov ecx,[rcx+r8]
    cmp rcx,rax
    jne .bad
    add r8,4
    sub rdx,4
    cmp rax,rdx
    ja .bad
    call .mippick
    add r8,rax
    mov rcx,[rbp-8]
    call .mipnext
    dec dword [rbp-104]
    jnz .k1loop
    cmp r8,[rbp-16]
    jne .bad
    jmp .mipselected
.ktx2:
    ; KTX2 index in logical order (largest first), payloads physically
    ; smallest first. Validate all offsets, expected sizes and full span.
    cmp rdx,124
    jb .bad
    cmp dword [rcx+8],0x0a1a0a0d
    jne .bad
    cmp dword [rcx+16],1
    jne .bad
    cmp qword [rcx+28],0 ; depth/layers
    jne .bad
    cmp dword [rcx+36],1
    jne .bad
    cmp dword [rcx+44],0
    jne .bad
    cmp qword [rcx+64],0 ; no supercompression global data
    jne .bad
    cmp qword [rcx+72],0
    jne .bad
    ; Identify Vulkan format and required exact canonical DFD length.
    mov dword [rbp-164],92 ; descriptor size
    mov dword [rbp-168],4  ; texel/block alignment
    mov dword [rbp-172],1  ; transfer function linear
    mov eax,[rcx+12]
    cmp eax,37
    je .k2format
    cmp eax,44
    je .k2format
    mov dword [rbp-172],2
    cmp eax,43 ; R8G8B8A8_SRGB
    je .k2format
    cmp eax,50 ; B8G8R8A8_SRGB
    je .k2format
    mov edx,1
    cmp eax,133 ; BC1 RGBA UNORM
    je .k2block_linear
    cmp eax,134 ; BC1 RGBA SRGB
    je .k2block
    mov edx,2
    cmp eax,135
    je .k2block_linear
    cmp eax,136
    je .k2block
    mov edx,3
    cmp eax,137
    je .k2block_linear
    cmp eax,138
    je .k2block
    mov edx,7
    cmp eax,145
    je .k2block_linear
    cmp eax,146
    je .k2block
    mov edx,10
    cmp eax,131 ; BC1 RGB UNORM
    je .k2block_linear
    cmp eax,132 ; BC1 RGB SRGB
    je .k2block
    mov edx,4
    cmp eax,139 ; BC4 UNORM
    je .k2block_linear
    mov edx,8
    cmp eax,140 ; BC4 SNORM
    je .k2block_linear
    mov edx,5
    cmp eax,141 ; BC5 UNORM
    je .k2block_linear
    mov edx,9
    cmp eax,142 ; BC5 SNORM
    jne .bad
    jmp .k2block_linear
.k2block_linear:
    mov dword [rbp-172],1
.k2block:
    cmp dword [rcx+40],0
    je .bad
    call .setblock
    mov eax,[rbp-160]
    mov [rbp-168],eax
    mov dword [rbp-164],44
    cmp edx,2
    je .k2twosamples
    cmp edx,3
    je .k2twosamples
    cmp edx,5
    je .k2twosamples
    cmp edx,9
    jne .k2format
.k2twosamples:
    mov dword [rbp-164],60
.k2format:
    mov eax,[rbp-164]
    cmp eax,[rcx+52]
    jne .bad
    mov r10d,[rcx+20]
    mov r11d,[rcx+24]
    mov eax,[rcx+40]
    call .mipinit
    test eax,eax
    jz .bad
    mov eax,[rbp-104]
    imul eax,24
    add eax,80
    cmp eax,[rcx+48]
    jne .bad
    mov r8d,eax ; DFD offset
    mov [rbp-232],r8d
    add eax,[rbp-164]
    cmp rax,[rbp-16]
    ja .bad
    mov edx,[rcx+60]
    cmp edx,1048576
    ja .bad
    test edx,edx
    jz .k2nometa
    cmp eax,[rcx+56] ; KVD follows DFD directly
    jne .bad
    mov r8,rax
    add rax,rdx
    cmp rax,[rbp-16]
    ja .bad
    mov [rbp-240],rax
    lea rcx,[rcx+r8]
    mov r8d,2
    call .ktxkv
    test eax,eax
    jz .bad
    mov rcx,[rbp-8]
    mov rax,[rbp-240]
    jmp .k2meta
.k2nometa:
    cmp dword [rcx+56],0
    jne .bad
.k2meta:
    mov [rbp-240],rax ; metadata/DFD end, padding checked from here
    mov r8d,[rbp-232]
    mov edx,[rbp-168]
    dec edx
    add eax,edx
    not edx
    and eax,edx
    cmp rax,[rbp-16]
    ja .bad
    mov [rbp-136],rax ; first payload must begin here
    mov rdx,[rbp-240]
.padcheck:
    cmp rdx,rax
    je .dfdstart
    cmp byte [rcx+rdx],0
    jne .bad
    inc edx
    jmp .padcheck
.dfdstart:
    add r8,rcx ; pointer to DFD
    mov eax,[rbp-164]
    cmp [r8],eax
    jne .bad
    cmp dword [r8+4],0 ; Khronos basic descriptor
    jne .bad
    sub eax,4
    shl eax,16
    or eax,2 ; DFD version 2
    cmp [r8+8],eax
    jne .bad
    mov eax,[rbp-172]
    shl eax,16
    or eax,0x100 ; straight, BT.709
    cmp dword [rbp-156],0
    jne .dfdbc
    or eax,1 ; RGBSDA
    cmp [r8+12],eax
    jne .bad
    cmp dword [r8+16],0
    jne .bad
    cmp dword [r8+20],4 ; bytesPlane[0]
    jne .bad
    cmp dword [r8+24],0
    jne .bad
    cmp dword [rcx+12],37 ; VK_FORMAT_R8G8B8A8_UNORM
    je .dfdrgba
    cmp dword [rcx+12],43 ; R8G8B8A8_SRGB
    je .dfdrgba
    cmp dword [r8+28],0x02070000
    jne .bad
    cmp dword [r8+60],0x00070010
    jne .bad
    mov dword [rbp-40],0
    jmp .dfdcommon
.dfdrgba:
    cmp dword [r8+28],0x00070000
    jne .bad
    cmp dword [r8+60],0x02070010
    jne .bad
    mov dword [rbp-40],1
.dfdcommon:
    cmp dword [r8+44],0x01070008
    jne .bad
    mov eax,0x0f070018
    cmp dword [rbp-172],2
    jne .rawalpha
    or eax,0x10000000 ; sRGB alpha sample is linear
.rawalpha:
    cmp [r8+76],eax
    jne .bad
%assign __v78sample 0
%rep 4
    cmp qword [r8+32+16*__v78sample],0
    jne .bad
    cmp dword [r8+40+16*__v78sample],255
    jne .bad
%assign __v78sample __v78sample+1
%endrep
%undef __v78sample
    jmp .dfddone
.dfdbc:
    ; DFD models: BC1A=128, BC2=129, BC3=130, BC7=134.
    mov edx,[rbp-156]
    mov r9d,edx
    cmp edx,10 ; opaque BC1 RGB shares BC1A DFD model
    jne .bcrgtcmodel
    mov r9d,1
    jmp .bcmodel
.bcrgtcmodel:
    cmp r9d,8
    jb .bcmodel
    sub r9d,4 ; signed BC4 and BC5 have same DFD model
.bcmodel:
    lea eax,[rax+r9+127]
    cmp [r8+12],eax
    jne .bad
    cmp dword [r8+16],0x00000303 ; block footprint 4x4
    jne .bad
    mov eax,[rbp-160]
    cmp [r8+20],eax
    jne .bad
    cmp dword [r8+24],0
    jne .bad
    ; One sample for BC1A (channel ALPHAPRESENT) or BC7 (all channels);
    ; two 64-bit samples for BC2/3, alpha first then color.
    cmp edx,1
    je .dfdbc1
    cmp edx,10
    je .dfdbc1rgb
    cmp edx,7
    je .dfdbc7
    cmp r9d,4
    jae .dfdrgtc
    mov eax,0x0f3f0000
    cmp dword [rbp-172],2
    jne .bcfirst
    or eax,0x10000000 ; alpha is always linear
.bcfirst:
    cmp [r8+28],eax
    jne .bad
    cmp dword [r8+44],0x003f0040
    jne .bad
    cmp qword [r8+48],0
    jne .bad
    cmp dword [r8+56],0xffffffff
    jne .bad
    jmp .bcsample0
; One or two 64-bit RGTC samples, no alpha/color conversion. Signed
; sample qualifier and range must agree with Vulkan format exactly.
.dfdrgtc:
    mov [rbp-176],r10d
    mov [rbp-180],r11d
    mov eax,0x003f0000
    xor r11d,r11d ; lower bound
    mov r10d,0xffffffff ; upper bound
    cmp edx,8
    jb .rgtcsample
    or eax,0x40000000
    mov r11d,0x80000000
    mov r10d,0x7fffffff
.rgtcsample:
    cmp [r8+28],eax
    jne .bad
    cmp dword [r8+32],0
    jne .bad
    cmp [r8+36],r11d
    jne .bad
    cmp [r8+40],r10d
    jne .bad
    cmp r9d,4
    je .rgtcdone
    or eax,0x01000040 ; green, offset 64
    cmp [r8+44],eax
    jne .bad
    cmp dword [r8+48],0
    jne .bad
    cmp [r8+52],r11d
    jne .bad
    cmp [r8+56],r10d
    jne .bad
.rgtcdone:
    mov r10d,[rbp-176]
    mov r11d,[rbp-180]
    jmp .dfddone
.dfdbc1rgb:
    cmp dword [r8+28],0x003f0000 ; color only
    jne .bad
    jmp .bcsample0
.dfdbc1:
    cmp dword [r8+28],0x013f0000
    jne .bad
    jmp .bcsample0
.dfdbc7:
    cmp dword [r8+28],0x007f0000
    jne .bad
.bcsample0:
    cmp qword [r8+32],0
    jne .bad
    cmp dword [r8+40],0xffffffff
    jne .bad
.dfddone:
    mov rax,[rbp-16]
    mov [rbp-144],rax ; preceding mip end (starts at EOF)
    mov qword [rbp-152],80 ; index cursor
.k2loop:
    mov rcx,[rbp-8]
    add rcx,[rbp-152]
    call .mipbytes
    cmp rax,[rcx+8]
    jne .bad
    cmp rax,[rcx+16]
    jne .bad
    mov r8,[rcx]
    mov edx,[rbp-168]
    dec edx
    test r8d,edx
    jnz .bad
    cmp r8,[rbp-136]
    jb .bad
    mov rdx,[rbp-144]
    sub rdx,r8
    jb .bad
    cmp rdx,rax
    jne .bad
    mov [rbp-144],r8
    call .mippick
    add qword [rbp-152],24
    call .mipnext
    dec dword [rbp-104]
    jnz .k2loop
    mov rax,[rbp-136]
    cmp [rbp-144],rax
    jne .bad
    jmp .mipselected
; Parse bounded KTX key/value records. Known non-transforming
; writer strings, identity swizzle, and supported 2D orientation only.
; Reject unknown metadata rather than silently misinterpreting textures,
; duplicates, invalid key/value lengths, bad padding, and KTX2 disorder.
; rcx=payload, edx=length, r8d=version. r10/r11 preserved.
.ktxkv:
    test edx,3
    jnz .kvfail
    mov [rbp-188],r8d
    mov dword [rbp-192],0 ; last/dedup bit mask
    mov [rbp-200],rcx ; cursor
    add rcx,rdx
    mov [rbp-208],rcx ; metadata end
.kvnext:
    mov rcx,[rbp-200]
    cmp rcx,[rbp-208]
    je .kvok
    mov rdx,[rbp-208]
    sub rdx,rcx
    cmp rdx,4
    jb .kvfail
    mov eax,[rcx]
    cmp eax,2
    jb .kvfail
    add rcx,4
    sub rdx,4
    cmp rax,rdx
    ja .kvfail
    lea r9,[rcx+rax]
    mov [rbp-216],r9 ; end of unpadded key/value
    add eax,3
    and eax,-4
    cmp rax,rdx
    ja .kvfail
    lea r8,[rcx+rax]
    mov [rbp-224],r8 ; end of padded record
    ; Key comparison never reads beyond this record. Exact NUL required.
    cmp r9,rcx
    jbe .kvfail
    mov rdx,r9
    sub rdx,rcx
    cmp rdx,15
    jb .kvshort
    mov rax,0x6e6569726f58544b ; KTXorien
    cmp [rcx],rax
    jne .kvshort
    cmp dword [rcx+8],0x69746174 ; tati
    jne .kvshort
    cmp word [rcx+12],0x6e6f ; on
    jne .kvshort
    cmp byte [rcx+14],0
    jne .kvfail
    add rcx,15
    mov edx,1 ; orientation order bit
    ; Value exact length/format depends on container generation.
    mov rax,r9
    sub rax,rcx
    cmp dword [rbp-188],1
    jne .kvori2
    cmp rax,8
    jne .kvfail
    cmp word [rcx],0x3d53 ; S=
    jne .kvfail
    cmp word [rcx+3],0x542c ; ,T
    jne .kvfail
    cmp byte [rcx+5],'='
    jne .kvfail
    cmp byte [rcx+7],0
    jne .kvfail
    mov al,[rcx+2]
    mov ah,[rcx+6]
    jmp .kvorivalue
.kvori2:
    cmp rax,3
    jne .kvfail
    cmp byte [rcx+2],0
    jne .kvfail
    mov ax,[rcx]
.kvorivalue:
    xor r8d,r8d
    cmp al,'r'
    je .kvorix
    cmp al,'l'
    jne .kvfail
    or r8d,1
.kvorix:
    cmp ah,'d'
    je .kvoriy
    cmp ah,'u'
    jne .kvfail
    or r8d,2
.kvoriy:
    mov [rbp-184],r8d
    jmp .kvseen
.kvshort:
    cmp rdx,11
    jb .kvwriter
    mov rax,0x7a7a69777358544b ; KTXswizz
    cmp [rcx],rax
    jne .kvwriter
    cmp word [rcx+8],0x656c ; le
    jne .kvwriter
    cmp byte [rcx+10],0
    jne .kvfail
    add rcx,11
    lea rax,[rcx+5]
    cmp rax,r9
    jne .kvfail
    cmp dword [rcx],'rgba'
    jne .kvfail
    cmp byte [rcx+4],0
    jne .kvfail
    mov edx,2 ; identity swizzle only
    jmp .kvseen
.kvwriter:
    cmp rdx,10
    jb .kvfail
    mov rax,0x657469727758544b ; KTXwrite
    cmp [rcx],rax
    jne .kvfail
    cmp byte [rcx+8],'r'
    jne .kvfail
    cmp byte [rcx+9],0
    jne .kvparams
    add rcx,10
    mov edx,4
    jmp .kvwritercheck
.kvparams:
    cmp rdx,18
    jb .kvfail
    mov rax,0x736d617261506353 ; ScParams
    cmp [rcx+9],rax
    jne .kvfail
    cmp byte [rcx+17],0
    jne .kvfail
    add rcx,18
    mov edx,8
.kvwritercheck:
    ; Provenance is ignored, but bounded and not interpreted/logged.
    mov rax,r9
    sub rax,rcx
    test rax,rax
    jz .kvfail
    cmp rax,65536
    ja .kvfail
.kvseen:
    mov eax,[rbp-192]
    test eax,edx
    jnz .kvfail
    cmp dword [rbp-188],2
    jne .kvmark
    cmp eax,edx ; current bit must exceed all previous bits combined
    jae .kvfail
.kvmark:
    or eax,edx
    mov [rbp-192],eax
    mov rcx,[rbp-216]
    mov r8,[rbp-224]
.kvpad:
    cmp rcx,r8
    je .kvrecorddone
    cmp byte [rcx],0
    jne .kvfail
    inc rcx
    jmp .kvpad
.kvrecorddone:
    mov [rbp-200],r8
    jmp .kvnext
.kvok:
    mov eax,1
    ret
.kvfail:
    xor eax,eax
    ret

; Flip selected output after decode; no reallocation, original dimensions
; and cache key unchanged. Budget conservative for two possible passes.
.orientpixels:
    mov rcx,[rbp-32]
    mov eax,[rcx+INF_OUTW]
    mov edx,[rcx+INF_OUTH]
    imul rdx,rax
    shl rdx,1
    sub rsp,40
    call BudgetCharge
    add rsp,40
    test eax,eax
    jz .orientdone
    mov rcx,[rbp-32]
    mov r8,[rcx+INF_OUTPTR]
    mov r10d,[rcx+INF_OUTW]
    mov r11d,[rcx+INF_OUTH]
    test dword [rbp-184],1
    jz .orientvertical
    mov rcx,r8
    mov r9d,r11d
.orienthrow:
    lea rdx,[rcx+r10*4-4]
.orienthpx:
    cmp rcx,rdx
    jae .orienthnext
    mov eax,[rcx]
    mov r8d,[rdx]
    mov [rcx],r8d
    mov [rdx],eax
    add rcx,4
    sub rdx,4
    jmp .orienthpx
.orienthnext:
    ; Derive next row from base and number of remaining rows.
    mov r8,[rbp-32]
    mov r8,[r8+INF_OUTPTR]
    dec r9d
    jz .orientvertical
    mov ecx,r11d
    sub ecx,r9d
    imul rcx,r10
    lea rcx,[r8+rcx*4]
    jmp .orienthrow
.orientvertical:
    test dword [rbp-184],2
    jz .orientok
    mov r8,[rbp-32]
    mov rcx,[r8+INF_OUTPTR]
    mov eax,r11d
    dec eax
    imul rax,r10
    lea rdx,[rcx+rax*4] ; bottom row
    mov r9d,r11d
    shr r9d,1
    jz .orientok
.orientvrow:
    xor r8d,r8d
.orientvpx:
    mov eax,[rcx+r8*4]
    mov r11d,[rdx+r8*4]
    mov [rcx+r8*4],r11d
    mov [rdx+r8*4],eax
    inc r8d
    cmp r8d,r10d
    jb .orientvpx
    lea rcx,[rcx+r10*4]
    mov eax,r10d
    shl rax,2
    sub rdx,rax
    dec r9d
    jnz .orientvrow
.orientok:
    mov eax,1
.orientdone:
    ret

; Internal leaf: save BC kind, set texel size, preserve edx.
.setblock:
    mov [rbp-156],edx
    mov dword [rbp-160],16
    cmp edx,1
    je .blocksmall
    cmp edx,4
    je .blocksmall
    cmp edx,8
    je .blocksmall
    cmp edx,10
    jne .blockset
.blocksmall:
    mov dword [rbp-160],8
.blockset:
    ret
; Exact byte count for 2D raw RGBA or ceil(width/4)*ceil(height/4) blocks.
.mipbytes:
    mov eax,r10d
    cmp dword [rbp-156],0
    jne .blockbytes
    imul rax,r11
    shl rax,2
    ret
.blockbytes:
    push rdx
    add eax,3
    shr eax,2
    lea edx,[r11d+3]
    shr edx,2
    imul rax,rdx
    mov edx,[rbp-160]
    imul rax,rdx
    pop rdx
    ret
; Internal leaf: validate source dimensions and level count. Input r10d/r11d
; and eax (0 means one supplied level), preserve rcx/r9.
.mipinit:
    test r10d,r10d
    jz .mipbad
    test r11d,r11d
    jz .mipbad
    cmp r10d,262144
    ja .mipbad
    cmp r11d,262144
    ja .mipbad
    mov edx,r10d
    cmp edx,r11d
    cmovb edx,r11d
    bsr edx,edx
    inc edx
    test eax,eax
    jnz .count
    mov eax,1
.count:
    cmp eax,edx
    ja .mipbad
    mov [rbp-104],eax
    mov eax,r10d
    imul rax,r11
    cmp rax,67108864
    ja .mipbad
    mov [rbp-96],r10d
    mov [rbp-100],r11d
    mov eax,1
    ret
.mipbad:
    xor eax,eax
    ret
; The best available mip not smaller than target, if it preserves the exact
; source aspect. Otherwise use level 0. Keep original dimensions for UI/cache.
; r8 payload offset, rax size, r10d/r11d geometry, preserve all.
.mippick:
    cmp qword [rbp-112],0
    je .pick
    push rax
    push rdx
    mov edx,[rbp-24]
    test edx,edx
    jz .skip_mip
    mov eax,r10d
    cmp eax,r11d
    cmovb eax,r11d
    cmp eax,edx
    jb .skip_mip
    mov eax,[rbp-96]
    imul rax,r11
    mov edx,[rbp-100]
    imul rdx,r10
    cmp rax,rdx
    jne .skip_mip
    pop rdx
    pop rax
.pick:
    mov [rbp-112],r8
    mov [rbp-120],rax
    mov [rbp-124],r10d
    mov [rbp-128],r11d
    ret
.skip_mip:
    pop rdx
    pop rax
    ret
.mipnext:
    shr r10d,1
    jnz .nextheight
    mov r10d,1
.nextheight:
    shr r11d,1
    jnz .nextdone
    mov r11d,1
.nextdone:
    ret
.mipselected:
    mov rcx,[rbp-8]
    add rcx,[rbp-112]
    mov rdx,[rbp-120]
    mov r10d,[rbp-124]
    mov r11d,[rbp-128]
    mov r9,[rbp-32] ; metadata parser may clobber info register
    cmp dword [rbp-156],0
    je .raw
    mov r8,r11
    shl r8,32
    or r8,r10
    mov eax,[rbp-156]
    mov [rsp+32],rax
    mov r9,[rbp-32]
    call DecodeBcBlocksNative
    mov r9,[rbp-32]
    cmp eax,1
    je .bcsize
    cmp eax,2
    jne .bcend
.bcsize:
    mov ecx,[rbp-96]
    mov [r9+INF_SRCW],ecx
    mov ecx,[rbp-100]
    mov [r9+INF_SRCH],ecx
.bcend:
    cmp eax,1
    jne .bcreturn
    jmp .ok
.bcreturn:
    leave
    ret
.pvr:
    cmp rdx,52
    jb .bad
    cmp dword [rcx+4],0 ; no premultiplication
    jne .bad
    cmp dword [rcx+16],1 ; linear or sRGB
    ja .bad
    cmp dword [rcx+32],1
    jne .bad
    cmp dword [rcx+36],1
    jne .bad
    cmp dword [rcx+40],1
    jne .bad
    cmp dword [rcx+44],0
    je .bad
    cmp dword [rcx+48],0 ; no orientation or other metadata
    jne .bad
    cmp dword [rcx+12],0 ; compressed format id
    je .pvrbc
    cmp dword [rcx+12],0x08080808
    jne .bad
    cmp dword [rcx+20],0
    jne .bad
    mov eax,[rcx+8]
    cmp eax,'rgba'
    je .pvrrgba
    cmp eax,'bgra'
    jne .bad
    mov dword [rbp-40],0
    jmp .pvrmode
.pvrrgba:
    mov dword [rbp-40],1
    jmp .pvrmode
.pvrbc:
    mov eax,[rcx+8]
    mov edx,1
    cmp eax,7 ; BC1
    je .pvrblock
    mov edx,2
    cmp eax,9 ; BC2
    je .pvrblock
    mov edx,3
    cmp eax,11 ; BC3
    je .pvrblock
    mov edx,7
    cmp eax,15 ; BC7
    je .pvrblock
    mov edx,4
    cmp eax,12 ; BC4
    je .pvrrgtc
    mov edx,5
    cmp eax,13 ; BC5
    jne .bad
.pvrrgtc:
    cmp dword [rcx+16],0 ; only linear
    jne .bad
    cmp dword [rcx+20],1
    ja .bad
    jne .pvrsetblock
    add edx,4 ; signed variant
    jmp .pvrsetblock
.pvrblock:
    cmp dword [rcx+20],0
    jne .bad
.pvrsetblock:
    call .setblock
.pvrmode:
    mov r10d,[rcx+28]
    mov r11d,[rcx+24]
    mov eax,[rcx+44]
    call .mipinit
    test eax,eax
    jz .bad
    mov r8d,52
.pvrloop:
    mov rdx,[rbp-16]
    sub rdx,r8
    jb .bad
    call .mipbytes
    cmp rax,rdx
    ja .bad
    call .mippick
    add r8,rax
    call .mipnext
    dec dword [rbp-104]
    jnz .pvrloop
    cmp r8,[rbp-16]
    jne .bad
    jmp .mipselected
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
    mov [r9+INF_OUTW],r10d
    mov [r9+INF_OUTH],r11d
    mov eax,[rbp-96]
    test eax,eax
    jz .srcraw
    mov [r9+INF_SRCW],eax
    mov eax,[rbp-100]
    mov [r9+INF_SRCH],eax
    jmp .srcready
.srcraw:
    mov [r9+INF_SRCW],r10d
    mov [r9+INF_SRCH],r11d
.srcready:
    mov rax,[rbp-48]
    shl rax,2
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
    je .copyvector
    ; Exactly eight complete pixels per AVX2 operation. Unaligned
    ; payload/output are supported; no speculative tail loads.
    cmp r10,8
    jb .swap
    vmovdqu ymm1,[rel ModernRgbaToBgraMask]
.swapvector:
    vmovdqu ymm0,[rcx]
    vpshufb ymm0,ymm0,ymm1
    vmovdqu [rdx],ymm0
    add rcx,32
    add rdx,32
    sub r10,8
    cmp r10,8
    jae .swapvector
    vzeroupper
    test r10,r10
    jz .ok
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
.copyvector:
    cmp r10,8
    jb .copy
.copyvectorloop:
    vmovdqu ymm0,[rcx]
    vmovdqu [rdx],ymm0
    add rcx,32
    add rdx,32
    sub r10,8
    cmp r10,8
    jae .copyvectorloop
    vzeroupper
    test r10,r10
    jz .ok
.copy:
    mov eax,[rcx]
    mov [rdx],eax
    add rcx,4
    add rdx,4
    dec r10
    jnz .copy
.ok:
    cmp dword [rbp-184],0
    je .oriented
    call .orientpixels
    test eax,eax
    jz .bad
.oriented:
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
    jz .iconclassic
    mov rdx,[rbp-80]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    leave
    jmp DecodePngNative
.iconclassic:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    leave
    jmp DecodeIcnsClassic
.bad:
    xor eax,eax
    leave
    ret


%include "icns_classic.inc"

section .rdata align=2
; vpshufb lane-local RGBA -> BGRA, exact alpha preservation.
align 32
ModernRgbaToBgraMask: db 2,1,0,3,6,5,4,7,10,9,8,11,14,13,12,15
                      db 2,1,0,3,6,5,4,7,10,9,8,11,14,13,12,15
ModernAstcShapes: db 4,4,5,4,5,5,6,5,6,6,8,5,8,6,8,8,10,5,10,6,10,8,10,10,12,10,12,12
section .text
