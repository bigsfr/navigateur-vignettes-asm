; JPEG XL VarDCT - header and TOC probe ONLY. Pure NASM x64, include after
; jxl_container.inc, independently of jxl.inc. No pixel decoder result.
; Based on ISO/IEC 18181-1 and libjxl 0.11.1 public format implementation.
; Supported: still RGB XYB, 8/10/12 integer bits, default color and opsin,
; no extra channels or extensions, regular final VarDCT frame, one pass,
; no crop/blend/flags/upsampling, default filter weights, unpermuted TOC (optional JXL_VARDCT_THUMB extended bounded permutation).
; ABI Win64 rcx=file, rdx=len, r8=disjoint out pointer, r9=out capacity.
; rc 1 header+TOC established, 0 malformed/truncated, 2 output too small,
; 4 unsupported. Never rc 1 means pixels. Output valid only on rc 1,
; except stage (+56) on failures with full output capacity.
; 64+2048*16 bytes. +0/+4 W/H, +8 depth, +12 regular type (0),
; +16/+20 AC/DC groups, +24/+28 X/B quant scales, +32 gab, +36 EPF,
; +40 data offset u64, +48 TOC count, +52 flags (=0), +56 stage.
; Entry offset,length u64 x2 from +64, codestream coordinates.
; Input <=256 Mio, each axis <=8192, <=16M pixels, <=2048 entries,
; bounded container segment reads, no allocator or variable extensions.
; Padding must be zero, TOC lengths must sum to exact codestream end.
%define JXVH_MAX_TOC 2048
%define JXVH_OUT_SIZE (64+16*JXVH_MAX_TOC)
%define JXVH_EXT_SIZE 0x500000
section .rdata
align 8
JxvhTocDist: dd 10,0,14,1024,22,17408,30,4211712
section .text
%macro JXVH_BITS 1
    mov rcx,r12
    mov rdx,r14
    lea r8,[rbp-72]
    mov r9d,%1
    call JxlcRdBits
    jc .invalid
%endmacro
%macro JXVH_ZERO 1
    JXVH_BITS %1
    test eax,eax
    jnz .unsupported
%endmacro
%macro JXVH_ONE 0
    JXVH_BITS 1
    test eax,eax
    jz .unsupported
%endmacro
%macro JXVH_ALIGN 0
    mov r9d,[rbp-72]
    neg r9d
    and r9d,7
    mov rcx,r12
    mov rdx,r14
    lea r8,[rbp-72]
    call JxlcRdBits
    jc .invalid
    test eax,eax
    jnz .invalid
%endmacro
JxlVarDctProbe:
    push rbp
    mov rbp,rsp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,1304                ; aligned call, shadow space, 1152 container
    test r8,r8
    jz .small
    cmp r9,JXVH_OUT_SIZE
    jb .small
    mov [rbp-88],r9
    mov dword [rbp-96],0
    mov r12,rcx
    mov r13,r8
    lea r14,[rbp-1280]
    mov rdi,r13
    xor eax,eax
    mov ecx,8
    rep stosq
    test r12,r12
    jz .invalid
    cmp rdx,268435456
    ja .unsupported
    mov r8,r14
    mov rcx,r12
    call JxlContainerExtract
    test eax,eax
    jnz .invalid
    mov dword [r13+56],1
    mov eax,[r14+JXLC_WIDTH]
    mov ecx,[r14+JXLC_HEIGHT]
    test eax,eax
    jz .invalid
    test ecx,ecx
    jz .invalid
    cmp eax,8192
    ja .unsupported
    cmp ecx,8192
    ja .unsupported
    mov [r13],eax
    mov [r13+4],ecx
    imul rax,rcx
    cmp rax,16777216
    ja .unsupported
    cmp dword [r14+JXLC_ORIENTATION],1
    jne .unsupported
    test dword [r14+JXLC_FLAGS],JXLC_F_EXTRA|JXLC_F_ANIMATED|JXLC_F_PREVIEW
    jnz .unsupported
    mov rax,[r14+JXLC_HDR_BITS]
    add rax,16
    jc .invalid
    mov [rbp-72],rax
    mov dword [r13+8],8
    test dword [r14+JXLC_FLAGS],JXLC_F_ALL_DEFAULT
    jnz .transforms
    ; JXLC_HDR_BITS after extra_fields=0.
    JXVH_ZERO 1                 ; floating point
    JXVH_BITS 2
    cmp eax,3
    je .extended
    lea eax,[rax*2+8]           ; depth 8, 10, 12
    jmp .depth
.extended:
    JXVH_BITS 6
    inc eax
.depth:
    cmp eax,8
    je .depth_ok
    cmp eax,10
    je .depth_ok
    cmp eax,12
    jne .unsupported
.depth_ok:
    mov [r13+8],eax
    JXVH_BITS 1                 ; modular16bit buffer hint
    JXVH_ZERO 2                 ; no extra channels
    JXVH_ONE                    ; XYB encoded
    JXVH_ONE                    ; default ColourEncoding (no ICC)
    JXVH_ZERO 2                 ; extensions U64 selector zero
.transforms:
    JXVH_ONE                    ; default CustomTransformData
    JXVH_ALIGN
    mov dword [r13+56],2
    mov dword [r13+24],3
    mov dword [r13+28],2
    mov dword [r13+32],1
    mov dword [r13+36],2
    JXVH_BITS 1                 ; all_default FrameHeader
    test eax,eax
    jnz .toc
    JXVH_ZERO 2                 ; regular frame
    JXVH_ZERO 1                 ; VarDCT
    JXVH_ZERO 2                 ; flags U64 selector zero
    JXVH_ZERO 2                 ; upsample selector 0 -> 1
    JXVH_BITS 3
    mov [r13+24],eax
    JXVH_BITS 3
    mov [r13+28],eax
    JXVH_ZERO 2                 ; one pass
    JXVH_ZERO 1                 ; no crop or custom origin
    JXVH_ZERO 2                 ; replace blend
    JXVH_ONE                    ; last frame
    JXVH_ZERO 2                 ; empty name
    JXVH_BITS 1                 ; loop filter default?
    test eax,eax
    jnz .frame_extensions
    JXVH_BITS 1
    mov [r13+32],eax
    test eax,eax
    jz .epf
    JXVH_ZERO 1                 ; custom Gaborish weights
.epf:
    JXVH_BITS 2
    mov [r13+36],eax
    test eax,eax
    jz .loop_extensions
    JXVH_ZERO 1                 ; custom EPF sharpness
    JXVH_ZERO 1                 ; custom EPF weights
    JXVH_ZERO 1                 ; custom EPF sigma
.loop_extensions:
    JXVH_ZERO 2
.frame_extensions:
    JXVH_ZERO 2
.toc:
    mov dword [r13+56],3
    mov eax,[r13]
    add eax,255
    shr eax,8
    mov ecx,[r13+4]
    add ecx,255
    shr ecx,8
    imul eax,ecx
    mov [r13+16],eax
    mov eax,[r13]
    add eax,2047
    shr eax,11
    mov ecx,[r13+4]
    add ecx,2047
    shr ecx,11
    imul eax,ecx
    mov [r13+20],eax
    mov ecx,[r13+16]
    cmp ecx,1
    je .single
    add ecx,eax
    add ecx,2
.single:
    cmp ecx,JXVH_MAX_TOC
    ja .unsupported
    mov [rbp-80],ecx
%ifdef JXL_VARDCT_THUMB
    JXVH_BITS 1                 ; permutation flag
    test eax,eax
    jz .toc_align
    cmp qword [rbp-88],JXVH_EXT_SIZE
    jb .unsupported
    mov rcx,[r14+JXLC_CS_PTR]
    test rcx,rcx
    jz .unsupported
    mov rdx,[r14+JXLC_CS_LEN]
    mov r8,[rbp-72]
    mov r9,r13
    mov eax,[rbp-80]
    mov [rsp+32],rax
    call JxlVReadTocPermutation
    test eax,eax
    jnz .unsupported
    mov [rbp-72],rdx
    mov dword [rbp-96],1
.toc_align:
%else
    JXVH_ZERO 1                 ; permutation
%endif
    JXVH_ALIGN
    xor ebx,ebx
    xor r15d,r15d
.sizes:
    cmp ebx,[rbp-80]
    jae .data
    mov rcx,r12
    mov rdx,r14
    lea r8,[rbp-72]
    lea r9,[JxvhTocDist]
    call JxlcRdU32
    jc .invalid
    add r15,rax
    jc .invalid
    cmp r15,[r14+JXLC_CS_LEN]
    ja .invalid
    mov ecx,ebx
    shl rcx,4
    mov [r13+64+rcx+8],rax
    inc ebx
    jmp .sizes
.data:
    JXVH_ALIGN
    mov rax,[rbp-72]
    shr rax,3
    mov [r13+40],rax
    add r15,rax
    jc .invalid
    cmp r15,[r14+JXLC_CS_LEN]
    ja .invalid
    jb .unsupported
    xor ebx,ebx
.offsets:
    cmp ebx,[rbp-80]
    jae .permute
    mov ecx,ebx
    shl rcx,4
    mov [r13+64+rcx],rax
    add rax,[r13+64+rcx+8]
    inc ebx
    jmp .offsets
.permute:
%ifdef JXL_VARDCT_THUMB
    cmp dword [rbp-96],0
    je .success
    ; Physical TOC -> logical table. Permutation is logical -> physical.
    lea rsi,[r13+64]
    lea rdi,[r13+0x11000]
    mov ecx,[rbp-80]
    shl ecx,1
    rep movsq
    xor ecx,ecx
.reorder:
    cmp ecx,[rbp-80]
    jae .success
    mov eax,[r13+0xc000+rcx*4]
    cmp eax,[rbp-80]
    jae .invalid
    shl eax,4
    mov edx,ecx
    shl edx,4
    mov r8,[r13+0x11000+rax]
    mov r9,[r13+0x11000+rax+8]
    mov [r13+64+rdx],r8
    mov [r13+64+rdx+8],r9
    inc ecx
    jmp .reorder
%endif
.success:
    mov eax,[rbp-80]
    mov [r13+48],eax
    mov dword [r13+56],4
    mov eax,1                   ; header and TOC only
    jmp .out
.invalid:
    xor eax,eax
    jmp .out
.small:
    mov eax,2
    jmp .out
.unsupported:
    mov eax,4
.out:
    add rsp,1304
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
%unmacro JXVH_BITS 1
%unmacro JXVH_ZERO 1
%unmacro JXVH_ONE 0
%unmacro JXVH_ALIGN 0
