; HEIF JPEG primary item: strict single-image ISO BMFF subset.
; All offsets are checked against enclosing boxes and declared mdat.
; No HEVC, AV1, thumbnail substitution, arbitrary JPEG scan or iref.
; Only volatile registers, local immutable extents.
%define HJ_BUF -8
%define HJ_LEN -16
%define HJ_THUMB -24
%define HJ_INFO -32
%define HJ_TOP -40
%define HJ_META0 -48
%define HJ_META1 -56
%define HJ_MDAT0 -64
%define HJ_MDAT1 -72
%define HJ_CHILD -80
%define HJ_PITM -88
%define HJ_IINF -96
%define HJ_ILOC -104
%define HJ_IPMA -112
%define HJ_ITEM0 -120
%define HJ_ITEM1 -128
%define HJ_W -136
%define HJ_H -144
%define HJ_HDLR -152
%define HJ_PROPS0 -160
%define HJ_PROPS1 -168
%define HJ_NEXT -176
%define HJ_ASSOC -184
%define HJ_BRANDS -192
%define HJ_COUNT -200

; rcx=current offset, rdx=parent end. Returns rax=payload offset,
; rdx=box end, r10d=type as LE ASCII. Zero on invalid. Only size32
; boxes with explicit sizes; no trailing/short/past-parent data.
HeifJpegBox81:
    cmp rcx,rdx
    ja .bad
    mov rax,rdx
    sub rax,rcx
    cmp rax,8
    jb .bad
    mov r8,[rbp+HJ_BUF]
    mov eax,[r8+rcx]
    bswap eax
    cmp eax,8
    jb .bad
    mov r10d,[r8+rcx+4]
    add rax,rcx
    cmp rax,rdx
    ja .bad
    mov rdx,rax
    lea rax,[rcx+8]
    ret
.bad:
    xor eax,eax
    ret

DecodeHeifJpeg81:
    push rbp
    mov rbp,rsp
    sub rsp,272
    mov [rbp+HJ_BUF],rcx
    mov [rbp+HJ_LEN],rdx
    mov [rbp+HJ_THUMB],r8
    mov [rbp+HJ_INFO],r9
    test r9,r9
    jz .bad0
    mov dword [r9+INF_DETAIL],81
    mov dword [r9+INF_SRCW],0
    mov dword [r9+INF_SRCH],0
    test rcx,rcx
    jz .bad
    cmp rdx,20
    jb .bad
    cmp rdx,2147483647
    ja .bad
    mov qword [rbp+HJ_META0],0
    mov qword [rbp+HJ_MDAT0],0
    mov qword [rbp+HJ_PITM],0
    mov qword [rbp+HJ_IINF],0
    mov qword [rbp+HJ_ILOC],0
    mov qword [rbp+HJ_IPMA],0
    mov qword [rbp+HJ_HDLR],0
    mov qword [rbp+HJ_PROPS0],0
    mov qword [rbp+HJ_ASSOC],0
    mov qword [rbp+HJ_W],0
    mov qword [rbp+HJ_BRANDS],0
    xor ecx,ecx
    call HeifJpegBox81
    test rax,rax
    jz .bad
    cmp r10d,'ftyp'
    jne .unsupported
    ; Require a still-image HEIF brand plus JPEG profile.
    mov [rbp+HJ_TOP],rdx
    sub rdx,rax
    cmp rdx,12
    jb .bad
    test edx,3
    jnz .bad
    cmp edx,256
    ja .unsupported
    mov r8,[rbp+HJ_BUF]
    mov ecx,[r8+rax]
    cmp ecx,'mif1'
    je .brandm
    cmp ecx,'jpeg'
    jne .unsupported
    or dword [rbp+HJ_BRANDS],2
    jmp .brandloop
.brandm:
    or dword [rbp+HJ_BRANDS],1
.brandloop:
    add rax,8
.bnext:
    cmp rax,[rbp+HJ_TOP]
    jae .brandsdone
    mov ecx,[r8+rax]
    cmp ecx,'mif1'
    je .bm
    cmp ecx,'jpeg'
    je .bj
    cmp ecx,'miaf'
    jne .unsupported
    jmp .bn
.bm:
    or dword [rbp+HJ_BRANDS],1
    jmp .bn
.bj:
    or dword [rbp+HJ_BRANDS],2
.bn:
    add rax,4
    jmp .bnext
.brandsdone:
    cmp dword [rbp+HJ_BRANDS],3
    jne .unsupported
    mov qword [rbp+HJ_COUNT],0
.top:
    mov rcx,[rbp+HJ_TOP]
    mov rdx,[rbp+HJ_LEN]
    cmp rcx,rdx
    je .topdone
    inc qword [rbp+HJ_COUNT]
    cmp qword [rbp+HJ_COUNT],64
    ja .unsupported
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HJ_TOP],rdx
    cmp r10d,'meta'
    je .meta
    cmp r10d,'mdat'
    je .mdat
    cmp r10d,'free'
    je .top
    cmp r10d,'skip'
    je .top
    jmp .unsupported
.meta:
    cmp qword [rbp+HJ_META0],0
    jne .bad
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,4
    jb .bad
    mov r8,[rbp+HJ_BUF]
    cmp dword [r8+rax],0
    jne .unsupported
    add rax,4
    mov [rbp+HJ_META0],rax
    mov [rbp+HJ_META1],rdx
    jmp .top
.mdat:
    cmp qword [rbp+HJ_MDAT0],0
    jne .unsupported
    mov [rbp+HJ_MDAT0],rax
    mov [rbp+HJ_MDAT1],rdx
    jmp .top
.topdone:
    cmp qword [rbp+HJ_META0],0
    je .bad
    cmp qword [rbp+HJ_MDAT0],0
    je .bad
    mov rax,[rbp+HJ_META0]
    mov [rbp+HJ_CHILD],rax
    mov qword [rbp+HJ_COUNT],0
.children:
    mov rcx,[rbp+HJ_CHILD]
    mov rdx,[rbp+HJ_META1]
    cmp rcx,rdx
    je .done
    inc qword [rbp+HJ_COUNT]
    cmp qword [rbp+HJ_COUNT],16
    ja .unsupported
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HJ_CHILD],rdx
    mov r8,[rbp+HJ_BUF]
    mov r9,rdx
    sub r9,rax
    cmp r10d,'hdlr'
    je .hdlr
    cmp r10d,'pitm'
    je .pitm
    cmp r10d,'iinf'
    je .iinf
    cmp r10d,'iloc'
    je .iloc
    cmp r10d,'iprp'
    je .iprp
    ; Unknown metadata, iref, idat, protection, grids etc. refused.
    jmp .unsupported
.hdlr:
    cmp qword [rbp+HJ_HDLR],0
    jne .bad
    cmp r9,25
    jb .bad
    cmp qword [r8+rax],0
    jne .unsupported
    cmp dword [r8+rax+8],'pict'
    jne .unsupported
    mov qword [rbp+HJ_HDLR],1
    jmp .children
.pitm:
    cmp qword [rbp+HJ_PITM],0
    jne .bad
    cmp r9,6
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    movzx ecx,word [r8+rax+4]
    rol cx,8
    test ecx,ecx
    jz .bad
    mov [rbp+HJ_PITM],rcx
    jmp .children
.iinf:
    cmp qword [rbp+HJ_IINF],0
    jne .bad
    cmp r9,6
    jb .bad
    cmp dword [r8+rax],0
    jne .unsupported
    cmp word [r8+rax+4],0x0100
    jne .unsupported
    lea rcx,[rax+6]
    call HeifJpegBox81
    test rax,rax
    jz .bad
    cmp r10d,'infe'
    jne .unsupported
    cmp rdx,[rbp+HJ_CHILD]
    jne .unsupported
    mov r9,rdx
    sub r9,rax
    cmp r9,13
    jb .bad
    cmp r9,512
    ja .unsupported
    cmp dword [r8+rax],2
    jne .unsupported
    cmp word [r8+rax+6],0
    jne .unsupported
    cmp dword [r8+rax+8],'jpeg'
    jne .unsupported
    movzx ecx,word [r8+rax+4]
    rol cx,8
    test ecx,ecx
    jz .bad
    cmp byte [r8+rdx-1],0
    jne .bad
    mov [rbp+HJ_IINF],rcx
    jmp .children
.iloc:
    cmp qword [rbp+HJ_ILOC],0
    jne .bad
    cmp r9,18
    jb .bad
    cmp dword [r8+rax],0
    jne .unsupported
    ; 32-bit offset + length; zero base offset; no external refs.
    cmp word [r8+rax+4],0x0044
    jne .unsupported
    cmp word [r8+rax+6],0x0100
    jne .unsupported
    cmp word [r8+rax+10],0
    jne .unsupported
    cmp word [r8+rax+12],0x0100
    jne .unsupported
    cmp r9,22
    jne .unsupported
    movzx ecx,word [r8+rax+8]
    rol cx,8
    test ecx,ecx
    jz .bad
    mov [rbp+HJ_ILOC],rcx
    mov ecx,[r8+rax+14]
    bswap ecx
    mov [rbp+HJ_ITEM0],rcx
    mov eax,[r8+rax+18]
    bswap eax
    cmp eax,4
    jb .bad
    add rax,rcx
    mov [rbp+HJ_ITEM1],rax
    jmp .children
.iprp:
    cmp qword [rbp+HJ_PROPS0],0
    jne .bad
    mov [rbp+HJ_PROPS0],rax
    mov [rbp+HJ_PROPS1],rdx
    mov [rbp+HJ_NEXT],rax
.prop:
    mov rcx,[rbp+HJ_NEXT]
    mov rdx,[rbp+HJ_PROPS1]
    cmp rcx,rdx
    je .children
    call HeifJpegBox81
    test rax,rax
    jz .bad
    mov [rbp+HJ_NEXT],rdx
    cmp r10d,'ipco'
    je .ipco
    cmp r10d,'ipma'
    je .ipma
    jmp .unsupported
.ipco:
    cmp qword [rbp+HJ_W],0
    jne .bad
    mov rcx,rax
    call HeifJpegBox81
    test rax,rax
    jz .bad
    cmp r10d,'ispe'
    jne .unsupported
    cmp rdx,[rbp+HJ_NEXT]
    jne .unsupported
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,12
    jne .bad
    cmp dword [r8+rax],0
    jne .unsupported
    mov ecx,[r8+rax+4]
    bswap ecx
    test ecx,ecx
    jz .bad
    cmp ecx,65535
    ja .unsupported
    mov [rbp+HJ_W],rcx
    mov ecx,[r8+rax+8]
    bswap ecx
    test ecx,ecx
    jz .bad
    cmp ecx,65535
    ja .unsupported
    mov [rbp+HJ_H],rcx
    jmp .prop
.ipma:
    cmp qword [rbp+HJ_IPMA],0
    jne .bad
    mov rcx,rdx
    sub rcx,rax
    cmp rcx,12
    jne .unsupported
    cmp dword [r8+rax],0
    jne .unsupported
    cmp dword [r8+rax+4],0x01000000
    jne .unsupported
    cmp byte [r8+rax+10],1
    jne .unsupported
    movzx ecx,byte [r8+rax+11]
    and ecx,127
    cmp ecx,1
    jne .bad
    movzx ecx,word [r8+rax+8]
    rol cx,8
    test ecx,ecx
    jz .bad
    mov [rbp+HJ_IPMA],rcx
    jmp .prop
.done:
    cmp qword [rbp+HJ_HDLR],1
    jne .bad
    mov rax,[rbp+HJ_PITM]
    test rax,rax
    jz .bad
    cmp rax,[rbp+HJ_IINF]
    jne .bad
    cmp rax,[rbp+HJ_ILOC]
    jne .bad
    cmp rax,[rbp+HJ_IPMA]
    jne .bad
    cmp qword [rbp+HJ_W],0
    je .bad
    mov rcx,[rbp+HJ_ITEM0]
    cmp rcx,[rbp+HJ_MDAT0]
    jb .bad
    mov rdx,[rbp+HJ_ITEM1]
    cmp rdx,[rbp+HJ_MDAT1]
    ja .bad
    cmp rcx,rdx
    jae .bad
    sub rdx,rcx
    add rcx,[rbp+HJ_BUF]
    cmp word [rcx],0xd8ff
    jne .bad
    cmp word [rcx+rdx-2],0xd9ff
    jne .bad
    mov r8,[rbp+HJ_THUMB]
    mov r9,[rbp+HJ_INFO]
    ; JPEG DQT/DHT initialise their fixed scratch region before SOF.
    cmp qword [r9+INF_WORKSIZE],JPG_PLANES
    jb .fixedshort
    cmp qword [r9+INF_WORKPTR],0
    je .bad
    call DecodeJpegNative
    test eax,eax
    jz .exit
    cmp eax,4
    jae .exit
    ; JPEG header and declared spatial extent must agree, including
    ; capacity negotiation; no successful mismatched image.
    mov rcx,[rbp+HJ_INFO]
    mov edx,[rcx+INF_SRCW]
    cmp edx,[rbp+HJ_W]
    jne .bad
    mov edx,[rcx+INF_SRCH]
    cmp edx,[rbp+HJ_H]
    jne .bad
    jmp .exit
.fixedshort:
    mov eax,[rbp+HJ_W]
    mov [r9+INF_SRCW],eax
    mov eax,[rbp+HJ_H]
    mov [r9+INF_SRCH],eax
    mov qword [r9+INF_WORKNEED],JPG_PLANES
    mov byte [r9+INF_DETAIL],17
    mov eax,3
    jmp .exit
.unsupported:
    mov eax,4
    jmp .exit
.bad:
    mov rcx,[rbp+HJ_INFO]
    mov dword [rcx+INF_DETAIL],81
.bad0:
    xor eax,eax
.exit:
    leave
    ret
