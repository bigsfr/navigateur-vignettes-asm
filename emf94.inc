; V94: bounded EMF/EMZ vector subset (GDI32 already a system dependency).
; Only structurally validated classic records are copied to a NEW stream.
; No GDI escape, bitmap, external profile, OpenGL, EMF+ drawing, or spool records.
; GDI is used only for the last rasterization step, not for untrusted parsing.
section .text
%define EMF94_MAX_BYTES 2097152
%define EMF94_MAX_REC 4096
%define EMF94_MAX_CHARS 16384
%define EMF94_MAX_COORD 1048576
%macro EMF94_COORDS 2
    lea rdx,[r11+%1]
    mov ecx,%2
%%loop:
    cmp dword [rdx],-EMF94_MAX_COORD
    jl .unsupported
    cmp dword [rdx],EMF94_MAX_COORD
    jg .unsupported
    add rdx,4
    dec ecx
    jnz %%loop
%endmacro
; rcx=source, rdx=length, r8=sanitized dst (>=length, disjoint), r9=result[5 dwords].
; Result = sanitized length, source width, source height, frame width, frame height.
; Return 1 accepted, 0 malformed, 4 unsupported. No external calls.
Emf94Sanitize:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-240],rsi
    mov [rbp-248],rdi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp rdx,88
    jb .bad
    cmp rdx,EMF94_MAX_BYTES
    ja .unsupported
    test edx,3
    jnz .bad
    cmp dword [rcx],1
    jne .bad
    mov eax,[rcx+4]
    cmp eax,88
    je .headsize
    cmp eax,108
    jne .unsupported
.headsize:
    cmp rax,rdx
    ja .bad
    mov [rbp-40],rax
    mov [rbp-48],rax
    cmp dword [rcx+40],0x464d4520
    jne .bad
    cmp dword [rcx+44],0x10000
    jne .unsupported
    cmp [rcx+48],edx
    jne .bad
    mov eax,[rcx+52]
    cmp eax,2
    jb .bad
    cmp eax,EMF94_MAX_REC
    ja .unsupported
    cmp word [rcx+58],0
    jne .bad
    movzx eax,word [rcx+56]
    cmp eax,1
    jb .bad
    cmp eax,256
    ja .unsupported
    mov [rbp-60],eax
    mov eax,[rcx+60]
    or eax,[rcx+64]
    or eax,[rcx+68]
    jnz .unsupported
    cmp dword [rcx+4],108
    jne .headdev
    mov eax,[rcx+88]
    or eax,[rcx+92]
    or eax,[rcx+96]
    jnz .unsupported
    ; micrometer fields must be positive/bounded if present
    mov eax,[rcx+100]
    dec eax
    cmp eax,EMF94_MAX_COORD-1
    ja .unsupported
    mov eax,[rcx+104]
    dec eax
    cmp eax,EMF94_MAX_COORD-1
    ja .unsupported
.headdev:
    mov r11,rcx
    EMF94_COORDS 8,8
    mov eax,[r11+16]
    sub eax,[r11+8]
    inc eax
    cmp eax,1
    jl .bad
    cmp eax,65536
    ja .unsupported
    mov [rbp-96],eax
    mov eax,[r11+20]
    sub eax,[r11+12]
    inc eax
    cmp eax,1
    jl .bad
    cmp eax,65536
    ja .unsupported
    mov [rbp-100],eax
    mov eax,[r11+32]
    sub eax,[r11+24]
    cmp eax,1
    jl .bad
    cmp eax,EMF94_MAX_COORD
    ja .unsupported
    mov [rbp-104],eax
    mov eax,[r11+36]
    sub eax,[r11+28]
    cmp eax,1
    jl .bad
    cmp eax,EMF94_MAX_COORD
    ja .unsupported
    mov [rbp-108],eax
    lea rdx,[r11+72]
    mov ecx,4
.devloop:
    mov eax,[rdx]
    dec eax
    cmp eax,EMF94_MAX_COORD-1
    ja .unsupported
    add rdx,4
    dec ecx
    jnz .devloop
    ; Device/mm scaling and frame geometry must agree within factor 8.
    ; Compare positive 64-bit products explicitly, no division by zero.
    mov eax,[rbp-104]
    mov ecx,[r11+72]
    imul rax,rcx
    mov edx,[rbp-96]
    mov ecx,[r11+80]
    imul rdx,rcx
    imul rdx,100
    mov rcx,rax
    shl rcx,3
    cmp rcx,rdx
    jb .unsupported
    mov rcx,rdx
    shl rcx,3
    cmp rcx,rax
    jb .unsupported
    mov eax,[rbp-108]
    mov ecx,[r11+76]
    imul rax,rcx
    mov edx,[rbp-100]
    mov ecx,[r11+84]
    imul rdx,rcx
    imul rdx,100
    mov rcx,rax
    shl rcx,3
    cmp rcx,rdx
    jb .unsupported
    mov rcx,rdx
    shl rcx,3
    cmp rcx,rax
    jb .unsupported
    mov eax,[rbp-96]
    cmp eax,[rbp-100]
    cmovb eax,[rbp-100]
    shl eax,2
    mov [rbp-164],eax
    mov dword [rbp-168],0      ; mapping state flags
    mov dword [rbp-52],1       ; record count input
    mov dword [rbp-56],1       ; record count sanitized
    mov dword [rbp-64],0       ; SaveDC depth
    mov dword [rbp-68],0       ; EMF+ dual comment lifecycle (0/1/2)
    mov dword [rbp-72],0       ; characters
    mov qword [rbp-160],0
    mov qword [rbp-152],0
    mov qword [rbp-144],0
    mov qword [rbp-136],0
    mov rsi,[rbp-8]
    mov rdi,[rbp-24]
    mov rcx,[rbp-40]
    rep movsb
.loop:
    mov rax,[rbp-40]
    mov rdx,[rbp-16]
    sub rdx,rax
    cmp rdx,8
    jb .bad
    mov r11,[rbp-8]
    add r11,rax
    mov r10d,[r11+4]
    cmp r10d,8
    jb .bad
    test r10d,3
    jnz .bad
    cmp r10,rdx
    ja .bad
    mov [rbp-80],r11
    mov [rbp-88],r10
    inc dword [rbp-52]
    cmp dword [rbp-52],EMF94_MAX_REC
    ja .unsupported
    mov eax,[r11]
    cmp eax,14
    je .eof
    cmp eax,70
    je .comment
    cmp eax,82
    je .font
    cmp eax,84
    je .text
    cmp eax,37
    je .select
    cmp eax,33
    je .save
    cmp eax,34
    je .restore
    cmp eax,9
    je .extent
    cmp eax,11
    je .extent
    cmp eax,10
    je .point
    cmp eax,12
    je .point
    cmp eax,27
    je .point
    cmp eax,54
    je .point
    cmp eax,30
    je .rectangle
    cmp eax,42
    je .rectangle
    cmp eax,43
    je .rectangle
    cmp eax,17
    je .mapmode
    cmp eax,18
    je .bkmode
    cmp eax,22
    je .textalign
    cmp eax,24
    je .color
    cmp eax,25
    je .color
    cmp eax,38
    je .pen
    cmp eax,39
    je .brush
    jmp .unsupported
.eof:
    cmp r10d,20
    jne .bad
    cmp dword [r11+8],0
    jne .unsupported
    mov eax,[r11+12]
    cmp eax,16
    je .eofpalette
    test eax,eax
    jnz .unsupported
.eofpalette:
    cmp dword [r11+16],20
    jne .bad
    mov rax,[rbp-40]
    add rax,r10
    cmp rax,[rbp-16]
    jne .bad
    mov rax,[rbp-8]
    mov eax,[rax+52]
    cmp eax,[rbp-52]
    jne .bad
    cmp dword [rbp-64],0
    jne .unsupported
    cmp dword [rbp-68],1
    je .unsupported
    jmp .copyeof
.extent:
    cmp r10d,16
    jne .bad
    mov eax,[r11]
    sub eax,9
    bts dword [rbp-168],eax     ; window/viewport extension once each
    jc .unsupported
    test dword [rbp-168],0x80000000
    jnz .unsupported
    mov eax,[r11+8]
    cmp eax,1
    jb .unsupported
    cmp eax,65536
    ja .unsupported
    mov edx,[rbp-96]
    shl edx,2
    cmp eax,edx
    ja .unsupported
    shl eax,2
    cmp eax,[rbp-96]
    jb .unsupported
    mov eax,[r11+12]
    cmp eax,1
    jb .unsupported
    cmp eax,65536
    ja .unsupported
    mov edx,[rbp-100]
    shl edx,2
    cmp eax,edx
    ja .unsupported
    shl eax,2
    cmp eax,[rbp-100]
    jb .unsupported
    jmp .copy
.point:
    cmp r10d,16
    jne .bad
    EMF94_COORDS 8,2
    mov eax,[r11]
    cmp eax,10
    je .origin
    cmp eax,12
    je .origin
    or dword [rbp-168],0x80000000
    jmp .copy
.origin:
    sub eax,5
    bts dword [rbp-168],eax
    jc .unsupported
    test dword [rbp-168],0x80000000
    jnz .unsupported
    jmp .copy
.rectangle:
    cmp r10d,24
    jne .bad
    EMF94_COORDS 8,4
    or dword [rbp-168],0x80000000
    jmp .copy
.mapmode:
    cmp r10d,12
    jne .bad
    bts dword [rbp-168],10
    jc .unsupported
    test dword [rbp-168],0x80000000
    jnz .unsupported
    mov eax,[r11+8]
    dec eax
    cmp eax,7
    ja .unsupported
    jmp .copy
.bkmode:
    cmp r10d,12
    jne .bad
    mov eax,[r11+8]
    dec eax
    cmp eax,1
    ja .unsupported
    jmp .copy
.color:
    cmp r10d,12
    jne .bad
    cmp byte [r11+11],2
    ja .unsupported
    jmp .copy
.textalign:
    cmp r10d,12
    jne .bad
    mov eax,[r11+8]
    test eax,~0x11f
    jnz .unsupported
    mov edx,eax
    and eax,6
    cmp eax,4
    je .unsupported
    and edx,24
    cmp edx,16
    je .unsupported
    jmp .copy
.save:
    cmp r10d,8
    jne .bad
    or dword [rbp-168],0x80000000
    inc dword [rbp-64]
    cmp dword [rbp-64],16
    ja .unsupported
    jmp .copy
.restore:
    cmp r10d,12
    jne .bad
    cmp dword [r11+8],-1
    jne .unsupported
    cmp dword [rbp-64],0
    je .bad
    dec dword [rbp-64]
    jmp .copy
.select:
    cmp r10d,12
    jne .bad
    mov eax,[r11+8]
    test eax,0x80000000
    jnz .stock
    test eax,eax
    jz .bad
    cmp eax,[rbp-60]
    jae .bad
    bt dword [rbp-160],eax
    jnc .bad
    jmp .copy
.stock:
    and eax,0x7fffffff
    cmp eax,19
    ja .unsupported
    cmp eax,9
    je .unsupported
    jmp .copy
.pen:
    cmp r10d,28
    jne .bad
    mov eax,[r11+12]
    test eax,eax
    jz .penwidth
    cmp eax,5
    jne .unsupported
.penwidth:
    cmp dword [r11+16],4096
    ja .unsupported
    cmp dword [r11+20],0
    jne .unsupported
    cmp byte [r11+27],2
    ja .unsupported
    jmp .newhandle
.brush:
    cmp r10d,24
    jne .bad
    cmp dword [r11+12],1
    ja .unsupported
    cmp byte [r11+19],2
    ja .unsupported
    cmp dword [r11+20],0
    jne .unsupported
    jmp .newhandle
.newhandle:
    mov eax,[r11+8]
    test eax,eax
    jz .bad
    cmp eax,[rbp-60]
    jae .bad
    bts dword [rbp-160],eax
    jc .unsupported
    jmp .copy
.font:
    ; LogFontPanose (332 bytes total) or exact common extended form (368).
    ; Re-emit a fixed Panose record with the basic LOGFONTW fields only.
    ; Unknown tail, vendor IDs and design vectors never reach GDI.
    cmp r10d,332
    je .fontlen
    cmp r10d,368
    jne .unsupported
.fontlen:
    mov eax,[r11+8]
    test eax,eax
    jz .bad
    cmp eax,[rbp-60]
    jae .bad
    bts dword [rbp-160],eax
    jc .unsupported
    mov eax,[r11+12]          ; height, signed
    cmp eax,-4096
    jl .unsupported
    cmp eax,4096
    jg .unsupported
    test eax,eax
    jz .unsupported
    cdq
    xor eax,edx
    sub eax,edx
    cmp eax,[rbp-164]
    ja .unsupported
    mov eax,[r11+16]
    cmp eax,[rbp-164]
    ja .unsupported
    cmp dword [r11+16],4096   ; width nonnegative
    ja .unsupported
    cmp dword [r11+20],0      ; no rotation in this subset
    jne .unsupported
    cmp dword [r11+24],0
    jne .unsupported
    cmp dword [r11+28],1000
    ja .unsupported
    cmp byte [r11+32],1
    ja .unsupported
    cmp byte [r11+33],1
    ja .unsupported
    cmp byte [r11+34],1
    ja .unsupported
    ; Font face must terminate within LOGFONTW (32 UTF16 units).
    lea rdx,[r11+40]
    mov ecx,32
.fontname:
    movzx eax,word [rdx]
    test eax,eax
    jz .fontcopy
    cmp eax,32
    jb .unsupported
    cmp eax,47
    je .unsupported
    cmp eax,92
    je .unsupported
    add rdx,2
    dec ecx
    jnz .fontname
    jmp .bad
.fontcopy:
    mov rdi,[rbp-24]
    add rdi,[rbp-48]
    mov rsi,r11
    mov ecx,104
    rep movsb
    xor eax,eax
    mov ecx,228
    rep stosb
    mov rax,[rbp-24]
    add rax,[rbp-48]
    mov dword [rax+4],332
    add qword [rbp-48],332
    inc dword [rbp-56]
    jmp .skip
.text:
    cmp r10d,76
    jb .bad
    or dword [rbp-168],0x80000000
    EMF94_COORDS 8,4
    EMF94_COORDS 36,2
    EMF94_COORDS 56,4
    mov eax,[r11+24]
    dec eax
    cmp eax,1
    ja .unsupported
    ; finite positive page scales, 1/1024..8192; disallow NaN/Inf.
    mov eax,[r11+28]
    cmp eax,0x3a800000
    jb .unsupported
    cmp eax,0x46000000
    ja .unsupported
    mov eax,[r11+32]
    cmp eax,0x3a800000
    jb .unsupported
    cmp eax,0x46000000
    ja .unsupported
    mov ecx,[r11+44]
    test ecx,ecx
    jz .unsupported
    cmp ecx,4096
    ja .unsupported
    add [rbp-72],ecx
    cmp dword [rbp-72],EMF94_MAX_CHARS
    ja .unsupported
    test dword [r11+52],~6     ; ordinary Unicode, clip/opaque rectangles only.
    jnz .unsupported
    mov edx,[r11+48]
    cmp edx,76
    jb .bad
    test edx,1
    jnz .bad
    lea rax,[rdx+rcx*2]
    cmp rax,r10
    ja .bad
    mov [rbp-112],edx
    mov [rbp-116],eax
    lea rdx,[r11+rdx]
    ; Validate UTF-16 surrogate pairs, never read beyond declared chars.
.utf:
    movzx eax,word [rdx]
    add rdx,2
    dec ecx
    cmp eax,0xd800
    jb .utfnext
    cmp eax,0xdbff
    ja .utflow
    test ecx,ecx
    jz .bad
    movzx eax,word [rdx]
    cmp eax,0xdc00
    jb .bad
    cmp eax,0xdfff
    ja .bad
    add rdx,2
    dec ecx
    jmp .utfnext
.utflow:
    cmp eax,0xdfff
    jbe .bad
.utfnext:
    test ecx,ecx
    jnz .utf
    mov edx,[r11+72]
    test edx,edx
    jz .copy
    cmp edx,76
    jb .bad
    test edx,3
    jnz .bad
    mov ecx,[r11+44]
    lea rax,[rdx+rcx*4]
    cmp rax,r10
    ja .bad
    cmp edx,[rbp-116]
    jae .dxvalid
    cmp eax,[rbp-112]
    ja .bad
.dxvalid:
    lea rdx,[r11+rdx]
    xor eax,eax
.dxloop:
    cmp dword [rdx],65536
    ja .unsupported
    add eax,[rdx]
    cmp eax,[rbp-164]
    ja .unsupported
    add rdx,4
    dec ecx
    jnz .dxloop
    jmp .copy
.comment:
    ; Only EMF+ dual stream containing state/object/GetDC records (no drawing).
    ; Never copy ANY comment bytes into the GDI stream.
    cmp r10d,16
    jb .bad
    mov eax,[r11+8]
    cmp eax,4
    jb .bad
    lea rdx,[rax+12]
    cmp rdx,r10
    jne .unsupported
    cmp dword [r11+12],0x2b464d45
    jne .unsupported
    mov dword [rbp-120],16
.plusloop:
    mov eax,[rbp-120]
    cmp eax,r10d
    je .skip
    mov rdx,r10
    sub rdx,rax
    cmp rdx,12
    jb .bad
    lea r8,[r11+rax]
    mov ecx,[r8+4]
    cmp ecx,12
    jb .bad
    test ecx,3
    jnz .bad
    cmp rcx,rdx
    ja .bad
    lea rax,[rcx-12]
    cmp [r8+8],eax
    ja .bad
    movzx eax,word [r8]
    cmp eax,0x4001
    je .plushead
    cmp dword [rbp-68],1
    jne .unsupported
    cmp eax,0x4002
    je .plusend
    cmp eax,0x4004
    je .plusstate12
    cmp eax,0x401e
    je .plusstate12
    cmp eax,0x4021
    je .plusstate12
    cmp eax,0x4022
    je .plusstate12
    cmp eax,0x4024
    je .plusstate12
    cmp eax,0x4034
    je .plusstate12
    cmp eax,0x4008
    je .plusobj
    cmp eax,0x402a
    je .plusmatrix
    cmp eax,0x4030
    je .plusclip
    jmp .unsupported
.plushead:
    cmp dword [rbp-68],0
    jne .unsupported
    cmp word [r8+2],1        ; dual mode (not EMF+ only).
    jne .unsupported
    cmp ecx,28
    jne .bad
    cmp dword [r8+8],16
    jne .bad
    mov dword [rbp-68],1
    jmp .plusnext
.plusend:
    cmp ecx,12
    jne .bad
    cmp dword [r8+8],0
    jne .bad
    mov dword [rbp-68],2
    jmp .plusnext
.plusstate12:
    cmp ecx,12
    jne .bad
    cmp dword [r8+8],0
    jne .bad
    jmp .plusnext
.plusobj:
    ; Only small state object declaration matching the demonstrated family.
    cmp ecx,24
    jne .unsupported
    cmp dword [r8+8],12
    jne .bad
    jmp .plusnext
.plusmatrix:
    cmp ecx,36
    jne .bad
    cmp dword [r8+8],24
    jne .bad
    jmp .plusnext
.plusclip:
    cmp ecx,16
    jne .bad
    cmp dword [r8+8],4
    jne .bad
.plusnext:
    add [rbp-120],ecx
    jmp .plusloop
.copyeof:
    mov dword [rbp-124],1
    jmp .copyrec
.copy:
    mov dword [rbp-124],0
.copyrec:
    mov rsi,[rbp-80]
    mov rdi,[rbp-24]
    add rdi,[rbp-48]
    mov rcx,[rbp-88]
    rep movsb
    mov rax,[rbp-88]
    add [rbp-48],rax
    inc dword [rbp-56]
    cmp dword [rbp-124],1
    je .done
.skip:
    mov rax,[rbp-88]
    add [rbp-40],rax
    jmp .loop
.done:
    mov rax,[rbp-24]
    mov edx,[rbp-48]
    mov [rax+48],edx
    mov ecx,[rbp-56]
    mov [rax+52],ecx
    mov rax,[rbp-32]
    mov [rax],edx
    mov edx,[rbp-96]
    mov [rax+4],edx
    mov edx,[rbp-100]
    mov [rax+8],edx
    mov edx,[rbp-104]
    mov [rax+12],edx
    mov edx,[rbp-108]
    mov [rax+16],edx
    mov eax,1
    jmp .ret
.unsupported:
    mov eax,4
    jmp .ret
.bad:
    xor eax,eax
.ret:
    mov rsi,[rbp-240]
    mov rdi,[rbp-248]
    leave
    ret

DecodeEmzNative:
    lea r10,[DecodeEmfNative]
    jmp DecodeGzipVectorNative

; Standard decode ABI. Rasterize the sanitized subset using GDI only.
; White opaque background; render up to 4x requested box, max 1024px/axis.
DecodeEmfNative:
    push rbp
    mov rbp,rsp
    sub rsp,320
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov [rbp-240],rsi
    mov [rbp-248],rdi
    mov qword [rbp-64],0        ; HENHMETAFILE
    mov qword [rbp-72],0        ; HDC
    mov qword [rbp-80],0        ; HBITMAP
    mov qword [rbp-88],0        ; old selected bitmap
    mov qword [rbp-96],0        ; DIB bits
    mov dword [rbp-100],0       ; result
    mov dword [r9+INF_DETAIL],94+(1<<8)
    cmp rdx,88
    jb .ret
    cmp rdx,EMF94_MAX_BYTES
    ja .unsupported
    cmp dword [rcx],1
    jne .ret
    mov rax,[r9+INF_WORKPTR]
    test rax,rax
    jz .worksmall
    cmp [r9+INF_WORKSIZE],rdx
    jb .worksmall
    mov [rbp-40],rax
    mov rcx,r9
    call BudgetInit
    mov rcx,[rbp-32]
    mov rdx,[rbp-16]
    shl rdx,5
    call BudgetCharge
    test eax,eax
    jz .ret
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-40]
    lea r9,[rbp-128]            ; [length, srcW,H, frameW,H]
    call Emf94Sanitize
    cmp eax,4
    je .unsupported
    test eax,eax
    jz .ret
    mov r9,[rbp-32]
    mov ecx,[rbp-124]
    mov [r9+INF_SRCW],ecx
    mov ecx,[rbp-120]
    mov [r9+INF_SRCH],ecx
    mov dword [r9+INF_DETAIL],94+(2<<8)
    mov ecx,[rbp-24]
    cmp ecx,1
    jb .unsupported
    cmp ecx,256
    ja .unsupported
    shl ecx,2
    ; Frame ratio is what PlayEnhMetaFile uses. Render 4x for downsampling.
    mov eax,[rbp-116]
    cmp eax,[rbp-112]
    jb .tall
    mov [rbp-52],ecx
    mov eax,[rbp-112]
    imul rax,rcx
    xor edx,edx
    mov ecx,[rbp-116]
    div rcx
    test eax,eax
    jnz .widthh
    inc eax
.widthh:
    mov [rbp-56],eax
    jmp .dims
.tall:
    mov [rbp-56],ecx
    mov eax,[rbp-116]
    imul rax,rcx
    xor edx,edx
    mov ecx,[rbp-112]
    div rcx
    test eax,eax
    jnz .heightw
    inc eax
.heightw:
    mov [rbp-52],eax
.dims:
    mov eax,[rbp-52]
    mov [r9+INF_OUTW],eax
    mov eax,[rbp-56]
    mov [r9+INF_OUTH],eax
    mov dword [r9+INF_SCALE],1
    mov dword [r9+INF_FMT],'V'
    mov eax,[rbp-52]
    imul eax,[rbp-56]
    shl eax,2
    mov [rbp-48],rax
    cmp rax,[r9+INF_OUTCAP]
    ja .outsmall
    cmp qword [r9+INF_OUTPTR],0
    je .outsmall
    mov rcx,r9
    mov rdx,rax
    shl rdx,3
    call BudgetCharge
    test eax,eax
    jz .ret
    mov ecx,[rbp-128]
    mov rdx,[rbp-40]
    call SetEnhMetaFileBits
    test rax,rax
    jz .gdierr
    mov [rbp-64],rax
    xor ecx,ecx
    call CreateCompatibleDC
    test rax,rax
    jz .gdierr
    mov [rbp-72],rax
    ; BITMAPINFOHEADER 40 bytes, top-down 32-bit BI_RGB.
    lea rdi,[rbp-176]
    xor eax,eax
    mov ecx,40
    rep stosb
    mov dword [rbp-176],40
    mov eax,[rbp-52]
    mov [rbp-172],eax
    mov eax,[rbp-56]
    neg eax
    mov [rbp-168],eax
    mov dword [rbp-164],0x00200001
    mov eax,[rbp-48]
    mov [rbp-156],eax
    mov rcx,[rbp-72]
    lea rdx,[rbp-176]
    xor r8d,r8d
    lea r9,[rbp-96]
    mov qword [rsp+32],0
    mov qword [rsp+40],0
    call CreateDIBSection
    test rax,rax
    jz .gdierr
    mov [rbp-80],rax
    cmp qword [rbp-96],0
    je .gdierr
    mov rcx,[rbp-72]
    mov rdx,[rbp-80]
    call SelectObject
    test rax,rax
    jz .gdierr
    cmp rax,-1
    je .gdierr
    mov [rbp-88],rax
    ; Solid white, including the alpha byte; after GDI force alpha=255.
    mov rdi,[rbp-96]
    mov rcx,[rbp-48]
    shr rcx,2
    mov eax,-1
    rep stosd
    mov qword [rbp-192],0
    mov eax,[rbp-52]
    mov [rbp-184],eax
    mov eax,[rbp-56]
    mov [rbp-180],eax
    mov rcx,[rbp-72]
    mov rdx,[rbp-64]
    lea r8,[rbp-192]
    call PlayEnhMetaFile
    test eax,eax
    jz .gdierr
    call GdiFlush
    test eax,eax
    jz .gdierr
    mov rsi,[rbp-96]
    mov r9,[rbp-32]
    mov rdi,[r9+INF_OUTPTR]
    mov rcx,[rbp-48]
    shr rcx,2
.pixels:
    lodsd
    or eax,0xff000000
    stosd
    dec rcx
    jnz .pixels
    mov dword [r9+INF_DETAIL],94+(3<<8)
    mov dword [rbp-100],1
    jmp .cleanup
.gdierr:
    mov r9,[rbp-32]
    mov dword [r9+INF_DETAIL],94+(4<<8)
.cleanup:
    cmp qword [rbp-88],0
    je .releasedc
    mov rcx,[rbp-72]
    mov rdx,[rbp-88]
    call SelectObject
.releasedc:
    cmp qword [rbp-72],0
    je .releasebitmap
    mov rcx,[rbp-72]
    call DeleteDC
.releasebitmap:
    cmp qword [rbp-80],0
    je .releasemeta
    mov rcx,[rbp-80]
    call DeleteObject
.releasemeta:
    cmp qword [rbp-64],0
    je .ret
    mov rcx,[rbp-64]
    call DeleteEnhMetaFile
    jmp .ret
.worksmall:
    mov rax,[rbp-16]
    mov [r9+INF_WORKNEED],rax
    mov dword [r9+INF_DETAIL],17
    mov dword [rbp-100],3
    jmp .ret
.outsmall:
    mov dword [r9+INF_DETAIL],16
    mov dword [rbp-100],2
    jmp .ret
.unsupported:
    mov dword [rbp-100],4
.ret:
    mov eax,[rbp-100]
    mov rsi,[rbp-240]
    mov rdi,[rbp-248]
    leave
    ret
