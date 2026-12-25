; Experimental bounded raw JPEG XL VarDCT SDR decoder.
; Win64 rcx raw codestream, rdx file length, r8 BGRA out, r9 info:
; +0/+4 W/H, +8 out cap bytes, +16 aligned work pointer,
; +24 work cap, +32 work required, +40 diagnostic stage.
; 1 full image, 2 out capacity, 3 work capacity, 4 unsupported/invalid,
; 0 invalid arguments. Work fixed 48 MiB, no allocations or I/O.
; Narrow supported subset: default color/matrices, 8-bit, XYB, flags
; zero, one DC group, multiple AC groups, 8-aligned dimensions 8..512,
; one histogram set, no custom quant/trees beyond underlying routines,
; strategy subset 0,2,5,6,7,10,11,12,13,18,19,20; EPF 0 or 1.
; Discard output on any failure. No partially successful thumbnails.
%define JVW_NEED      0x3000000
%define JVW_HEADER    0
%define JVW_PREFIX    0x9000
%define JVW_ST        0xa000
%define JVW_PWORK     0x10000
%define JVW_MWORK     0x500000
%define JVW_DC_RAW    0x1500000
%define JVW_DC        0x1510000
%define JVW_META      0x1520000
%define JVW_DCSCR     0x1530000
%define JVW_RECORDS   0x1540000
%define JVW_QF        0x1560000
%define JVW_SIGMA     0x1564000
%define JVW_SHARP     0x1568000
%define JVW_SEEN      0x1569000
%define JVW_COUNTS    0x156a000
%define JVW_EWORK     0x1600000
%define JVW_WINDOW    0x1e00000
%define JVW_LEHMER    0x2000000
%define JVW_GST       0x2181000
%define JVW_CODE      0x2182000
%define JVW_SCAN      0x2190000
%define JVW_IMAGE     0x2300000
%define JVW_FILTER    0x2600000
%define JVW_BWORK     0x2a00000
%define JVW_QBLOCK    0x2a30000
%define JVW_BLOCKOUT  0x2a40000
%define JVW_DCPATCH   0x2a50000
%define JVW_NATURAL   0x2a51000
%define JVW_OSCRATCH  0x2a55000
%define JVW_NZERO     0x2a59000
%define JVW_BCTX      0x2a5c000
section .rdata
align 4
; strategy dimension table pairs, zero for not implemented.
JVWShape: db 1,1, 0,0, 1,1, 0,0, 0,0, 4,4, 1,2, 2,1
          db 0,0, 0,0, 2,4, 4,2, 1,1, 1,1, 0,0, 0,0, 0,0, 0,0
          db 8,8, 4,8, 8,4
JVWOrder: db 0,1,1,1,2,3,4,4,5,5,6,6,1,1,1,1,1,1,7,8,8
JVWOrdOff: dd 0,192,384,1152,4224,4608,5376,6912,19200,25344,74496,99072,295680
JVWScale: dd 1.5625,1.25,1.0,0.8,0.64,0.512,0.4096,0.32768
JVW65536: dd 65536.0
JVWOne: dd 1.0
section .text
%define D 32
%define L_W 192
%define L_H 196
%define L_BW 200
%define L_BH 204
%define L_N 208
%define L_PIX 212
%define L_NGX 216
%define L_NG 220
%define L_PREC 224
%define L_T 228
%define L_TILES 232
%define L_ORDERS 236
%define L_GI 240
%define L_REC 248
%define L_I 256
%define L_SCAN 264
%define L_ST 272
%define L_X 276
%define L_Y 280
%define L_BX 284
%define L_BY 288
%define L_QF 292
%define L_SIZE 296
%define L_ORDER 300
%define L_CH 304
%define L_FX 308
%define L_FB 312
%define L_GSCALE 316
%define L_SCAN_END 320
%macro JVW_DESCZERO 0
    lea rdi,[rsp+D]
    xor eax,eax
    mov ecx,20
    rep stosq
%endmacro
%macro JVW_SECTION 2
    mov eax,%1
    shl eax,4
    lea rax,[rbx+JVW_HEADER+64+rax]
    mov %2,[rax]
    add %2,r12
    mov r8,[rax+8]
%endmacro
%macro JVW_INITP 0
    lea rcx,[rbx+JVW_ST]
    call JxlE_InitReader
    test eax,eax
    jnz .unsupported
%endmacro
JxlVarDctDecodeRaw:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,376
    mov rbp,r9
    mov r12,rcx
    mov r13,rdx
    mov r15,r8
    xor eax,eax
    test rbp,rbp
    jz .done
    mov qword [rbp],0
    mov qword [rbp+32],JVW_NEED
    mov dword [rbp+40],1
    test r12,r12
    jz .done
    cmp r13,2
    jb .done
    cmp r13,0x1000000
    ja .unsupported
    cmp word [r12],0x0aff
    jne .unsupported
    mov rbx,[rbp+16]
    test rbx,rbx
    jz .work
    test bl,15
    jnz .work
    cmp qword [rbp+24],JVW_NEED
    jb .work
    mov rcx,r12
    mov rdx,r13
    lea r8,[rbx+JVW_HEADER]
    mov r9d,32832
    call JxlVarDctProbe
    cmp eax,1
    jne .unsupported
    cmp dword [rbx+8],8
    jne .unsupported
    cmp dword [rbx+20],1
    jne .unsupported
    cmp dword [rbx+16],2
    jb .unsupported
    cmp dword [rbx+16],4
    ja .unsupported
    cmp dword [rbx+36],1
    ja .unsupported
    mov eax,[rbx]
    mov [rbp],eax
    mov [rsp+L_W],eax
    mov ecx,[rbx+4]
    mov [rbp+4],ecx
    mov [rsp+L_H],ecx
    cmp eax,8
    jb .unsupported
    cmp ecx,8
    jb .unsupported
    cmp eax,512
    ja .unsupported
    cmp ecx,512
    ja .unsupported
    mov edx,eax
    or edx,ecx
    test edx,7
    jnz .unsupported
    imul eax,ecx
    mov [rsp+L_PIX],eax
    shl eax,2
    test r15,r15
    jz .outsmall
    cmp [rbp+8],rax
    jb .outsmall
    mov eax,[rsp+L_W]
    shr eax,3
    mov [rsp+L_BW],eax
    add eax,31
    shr eax,5
    mov [rsp+L_NGX],eax
    mov eax,[rsp+L_H]
    shr eax,3
    mov [rsp+L_BH],eax
    imul eax,[rsp+L_BW]
    mov [rsp+L_N],eax
    mov eax,[rbx+16]
    mov [rsp+L_NG],eax
    ; DC Global prefix.
    mov dword [rbp+40],2
    JVW_SECTION 0,rdx
    JVW_INITP
    lea rcx,[rbx+JVW_ST]
    lea rdx,[rbx+JVW_PWORK]
    mov r8d,0x400000
    call JxlE_SetWork
    lea rcx,[rbx+JVW_ST]
    lea rdx,[rbx+JVW_PREFIX]
    mov r8d,2880
    call JxlVdcGlobalPrefix
    test eax,eax
    jnz .unsupported
    lea r14,[rbx+JVW_PREFIX]
    cmp dword [r14+20],1
    jne .unsupported
    cmp dword [r14+24],1
    jne .unsupported
    cmp dword [r14+28],39
    jne .unsupported
    ; DC group plus AC metadata.
    mov dword [rbp+40],3
    JVW_DESCZERO
    JVW_SECTION 0,rdx
    mov [rsp+D],rdx
    mov [rsp+D+8],r8
    mov rax,[r14+56]
    mov [rsp+D+16],rax
    JVW_SECTION 1,rdx
    mov [rsp+D+24],rdx
    mov [rsp+D+32],r8
    mov eax,[rsp+L_BW]
    mov [rsp+D+40],eax
    mov eax,[rsp+L_BH]
    mov [rsp+D+44],eax
    lea rax,[rbx+JVW_DC_RAW]
    mov [rsp+D+48],rax
    mov eax,[rsp+L_N]
    lea rax,[rax*2+rax]
    mov [rsp+D+56],rax
    lea rax,[rbx+JVW_MWORK]
    mov [rsp+D+64],rax
    mov qword [rsp+D+72],0x1000000
    lea rax,[rbx+JVW_META]
    mov [rsp+D+96],rax
    mov qword [rsp+D+104],16384
    lea rcx,[rsp+D]
    call JxlVdcAcMetadata
    cmp eax,1
    jne .unsupported
    mov eax,[rsp+D+80]
    cmp eax,3
    ja .unsupported
    mov [rsp+L_PREC],eax
    ; Reject unreasonable DC coefficients before floating-point arithmetic.
    mov ecx,[rsp+L_N]
    lea ecx,[ecx*2+ecx]
    lea rdx,[rbx+JVW_DC_RAW]
.dc_bound:
    mov eax,[rdx]
    cmp eax,-131072
    jl .unsupported
    cmp eax,131072
    jg .unsupported
    add rdx,4
    dec ecx
    jnz .dc_bound
    mov eax,[rsp+D+112]
    mov [rsp+L_T],eax
    mov eax,[rsp+D+116]
    mov [rsp+L_TILES],eax
    mov rax,[rsp+D+120]
    mov rcx,[rsp+D+32]
    shl rcx,3
    cmp rax,rcx
    ja .unsupported
    sub rcx,rax
    cmp rcx,7
    ja .unsupported
    ; pad bits at end must be zero
    test ecx,ecx
    jz .metadata
    mov rdx,[rsp+D+24]
    mov rax,[rsp+D+32]
    movzx eax,byte [rdx+rax-1]
    neg ecx
    add ecx,8
    shr eax,cl
    test eax,eax
    jnz .unsupported
.metadata:
    mov dword [rbp+40],4
    mov eax,[rsp+L_BW]
    add eax,7
    shr eax,3
    mov ecx,[rsp+L_BH]
    add ecx,7
    shr ecx,3
    imul eax,ecx
    cmp [rsp+L_TILES],eax
    jne .unsupported
    lea rdi,[rbx+JVW_COUNTS]
    xor eax,eax
    mov ecx,4
    rep stosd
    lea rdi,[rbx+JVW_SEEN]
    mov ecx,[rsp+L_N]
    rep stosb
    mov eax,[rsp+L_TILES]
    lea rsi,[rbx+JVW_META+rax*8]
    mov [rsp+L_REC],rsi       ; strategy pointer
    mov eax,[rsp+L_T]
    lea rdi,[rsi+rax*4]       ; QF-1
    lea rdx,[rdi+rax*4]       ; sharpness
    xor ecx,ecx
.sharp_loop:
    cmp ecx,[rsp+L_N]
    jae .maps
    mov eax,[rdx+rcx*4]
    cmp eax,7
    ja .unsupported
    mov [rbx+JVW_SHARP+rcx],al
    inc ecx
    jmp .sharp_loop
.maps:
    mov [rsp+L_SCAN],rdi
    xor r8d,r8d              ; block y
    xor r10d,r10d             ; transform index
.map_y:
    xor r9d,r9d              ; block x
.map_x:
    mov eax,r8d
    imul eax,[rsp+L_BW]
    add eax,r9d
    cmp byte [rbx+JVW_SEEN+rax],0
    jne .map_next
    cmp r10d,[rsp+L_T]
    jae .unsupported
    mov rsi,[rsp+L_REC]
    mov eax,[rsi+r10*4]
    cmp eax,20
    ja .unsupported
    mov [rsp+L_ST],eax
    lea rdx,[rel JVWShape]
    movzx ecx,byte [rdx+rax*2]
    movzx edx,byte [rdx+rax*2+1]
    test ecx,ecx
    jz .unsupported
    mov [rsp+L_BX],ecx
    mov [rsp+L_BY],edx
    lea eax,[r9+rcx]
    cmp eax,[rsp+L_BW]
    ja .unsupported
    mov eax,r9d
    and eax,31
    add eax,ecx
    cmp eax,32
    ja .unsupported
    lea eax,[r8+rdx]
    cmp eax,[rsp+L_BH]
    ja .unsupported
    mov eax,r8d
    and eax,31
    add eax,edx
    cmp eax,32
    ja .unsupported
    mov rdi,[rsp+L_SCAN]
    mov eax,[rdi+r10*4]
    cmp eax,255
    ja .unsupported
    inc eax
    mov [rsp+L_QF],eax
    ; fill exact transform occupancy and quantization field
    xor r11d,r11d
.mark_y:
    mov eax,r8d
    add eax,r11d
    imul eax,[rsp+L_BW]
    add eax,r9d
    xor ecx,ecx
.mark_x:
    cmp byte [rbx+JVW_SEEN+rax],0
    jne .unsupported
    mov byte [rbx+JVW_SEEN+rax],1
    mov edx,[rsp+L_QF]
    mov [rbx+JVW_QF+rax*4],edx
    inc eax
    inc ecx
    cmp ecx,[rsp+L_BX]
    jb .mark_x
    inc r11d
    cmp r11d,[rsp+L_BY]
    jb .mark_y
    ; record by AC group
    mov eax,r8d
    shr eax,5
    imul eax,[rsp+L_NGX]
    mov ecx,r9d
    shr ecx,5
    add eax,ecx
    cmp eax,[rsp+L_NG]
    jae .unsupported
    mov ecx,[rbx+JVW_COUNTS+rax*4]
    cmp ecx,1024
    jae .unsupported
    inc dword [rbx+JVW_COUNTS+rax*4]
    shl eax,15
    shl ecx,5
    add eax,ecx
    lea rdi,[rbx+JVW_RECORDS+rax]
    mov eax,r9d
    and eax,31
    mov [rdi],eax
    mov eax,r8d
    and eax,31
    mov [rdi+4],eax
    mov eax,[rsp+L_BX]
    mov [rdi+8],eax
    mov eax,[rsp+L_BY]
    mov [rdi+12],eax
    mov eax,[rsp+L_ST]
    lea rdx,[rel JVWOrder]
    movzx ecx,byte [rdx+rax]
    movzx eax,byte [r14+336+rcx]
    mov [rdi+16],eax
    movzx eax,byte [r14+349+rcx]
    mov [rdi+20],eax
    movzx eax,byte [r14+362+rcx]
    mov [rdi+24],eax
    mov eax,[rsp+L_ST]
    mov ecx,[rsp+L_QF]
    shl ecx,8
    or eax,ecx
    mov [rdi+28],eax
    inc r10d
.map_next:
    inc r9d
    cmp r9d,[rsp+L_BW]
    jb .map_x
    inc r8d
    cmp r8d,[rsp+L_BH]
    jb .map_y
    cmp r10d,[rsp+L_T]
    jne .unsupported
    ; Native DC reconstruction.
    mov dword [rbp+40],5
    JVW_DESCZERO
    mov eax,[rsp+L_BW]
    mov [rsp+D],eax
    mov eax,[rsp+L_BH]
    mov [rsp+D+4],eax
    lea rax,[rbx+JVW_DC_RAW]
    mov [rsp+D+8],rax
    lea rax,[rbx+JVW_DC]
    mov [rsp+D+16],rax
    lea rax,[rbx+JVW_DCSCR]
    mov [rsp+D+24],rax
    mov eax,[rsp+L_N]
    lea rax,[rax*2+rax]
    mov [rsp+D+32],rax
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,dword [r14]
    vmovss xmm1,[rel JVW65536]
    vdivss xmm1,xmm1,xmm0
    vmovss [rsp+L_GSCALE],xmm1
    vcvtsi2ss xmm0,xmm0,dword [r14+4]
    vdivss xmm1,xmm1,xmm0
    vmulss xmm0,xmm1,[r14+8]
    vmovss [rsp+D+40],xmm0
    vmulss xmm0,xmm1,[r14+12]
    vmovss [rsp+D+44],xmm0
    vmulss xmm0,xmm1,[r14+16]
    vmovss [rsp+D+48],xmm0
    vcvtsi2ss xmm2,xmm2,dword [r14+36]
    vcvtsi2ss xmm0,xmm0,dword [r14+48]
    vdivss xmm0,xmm0,xmm2
    vaddss xmm0,xmm0,[r14+40]
    vmovss [rsp+D+52],xmm0
    vcvtsi2ss xmm0,xmm0,dword [r14+52]
    vdivss xmm0,xmm0,xmm2
    vaddss xmm0,xmm0,[r14+44]
    vmovss [rsp+D+56],xmm0
    mov ecx,[rsp+L_PREC]
    neg ecx
    add ecx,127
    shl ecx,23
    mov [rsp+D+60],ecx
    lea rcx,[rsp+D]
    call JxlVDcPlanes
    cmp eax,1
    jne .unsupported
    ; AC Global
    mov dword [rbp+40],6
    JVW_SECTION 2,rdx
    JVW_INITP
    lea rcx,[rbx+JVW_ST]
    lea rdx,[rbx+JVW_EWORK]
    mov r8d,0x800000
    call JxlE_SetWork
    lea rcx,[rbx+JVW_ST]
    lea rdx,[rbx+JVW_WINDOW]
    mov r8d,0x40000
    call JxlE_SetWindow
    JVW_DESCZERO
    mov eax,[rsp+L_NG]
    mov [rsp+D],eax
    mov eax,[r14+32]
    mov [rsp+D+4],eax
    lea rax,[rbx+JVW_LEHMER]
    mov [rsp+D+8],rax
    mov qword [rsp+D+16],393984
    lea rax,[rbx+JVW_CODE]
    mov [rsp+D+24],rax
    lea rcx,[rbx+JVW_ST]
    lea rdx,[rsp+D]
    call JxlVAcGlobal
    test eax,eax
    jnz .unsupported
    cmp dword [rsp+D+32],1
    jne .unsupported
    mov eax,[rsp+D+36]
    mov [rsp+L_ORDERS],eax
    ; groups
    mov dword [rsp+L_GI],0
.group:
    mov dword [rbp+40],7
    mov eax,[rsp+L_GI]
    lea eax,[eax+3]
    shl eax,4
    lea rax,[rbx+64+rax]
    mov rdx,[rax]
    add rdx,r12
    mov r8,[rax+8]
    lea rcx,[rbx+JVW_GST]
    call JxlE_InitReader
    test eax,eax
    jnz .unsupported
    JVW_DESCZERO
    mov eax,[rsp+L_GI]
    shl eax,15
    lea rax,[rbx+JVW_RECORDS+rax]
    mov [rsp+D],rax
    mov [rsp+L_REC],rax
    mov eax,[rsp+L_GI]
    mov eax,[rbx+JVW_COUNTS+rax*4]
    mov [rsp+D+8],eax
    mov eax,[r14+32]
    mov [rsp+D+12],eax
    lea rax,[rbx+JVW_SCAN]
    mov [rsp+D+16],rax
    mov [rsp+L_SCAN],rax
    mov qword [rsp+D+24],196608
    lea rax,[rbx+JVW_NZERO]
    mov [rsp+D+64],rax
    lea rcx,[rbx+JVW_GST]
    lea rdx,[rbx+JVW_CODE]
    lea r8,[rsp+D]
    call JxlVAcGroup
    test eax,eax
    jnz .unsupported
    mov rcx,[rsp+D+32]
    cmp rcx,196608
    ja .unsupported
    lea rdx,[rbx+JVW_SCAN]
    lea rax,[rdx+rcx*4]
    mov [rsp+L_SCAN_END],rax
    test rcx,rcx
    jz .unsupported
.ac_bound:
    mov eax,[rdx]
    cmp eax,-2097152
    jl .unsupported
    cmp eax,2097152
    jg .unsupported
    add rdx,4
    dec rcx
    jnz .ac_bound
    mov dword [rsp+L_I],0
.block:
    mov dword [rbp+40],8
    mov rsi,[rsp+L_REC]
    mov eax,[rsp+L_I]
    shl eax,5
    add rsi,rax
    mov eax,[rsi]
    mov ecx,[rsi+4]
    mov [rsp+L_X],eax
    mov [rsp+L_Y],ecx
    mov eax,[rsp+L_GI]
    xor edx,edx
    div dword [rsp+L_NGX]
    shl eax,5
    shl edx,5
    add [rsp+L_X],edx
    add [rsp+L_Y],eax
    mov eax,[rsi+8]
    mov [rsp+L_BX],eax
    mov ecx,[rsi+12]
    mov [rsp+L_BY],ecx
    imul eax,ecx
    shl eax,6
    mov [rsp+L_SIZE],eax
    mov eax,[rsi+28]
    mov ecx,eax
    and eax,255
    shr ecx,8
    mov [rsp+L_ST],eax
    mov [rsp+L_QF],ecx
    lea rdx,[rel JVWOrder]
    movzx eax,byte [rdx+rax]
    mov [rsp+L_ORDER],eax
    mov ecx,[rsp+L_BX]
    mov edx,[rsp+L_BY]
    lea r8,[rbx+JVW_NATURAL]
    mov r9d,4096
    call JxlVNaturalOrder
    cmp eax,1
    jne .unsupported
    mov dword [rsp+L_CH],0
.scatter:
    JVW_DESCZERO
    lea rax,[rbx+JVW_NATURAL]
    mov [rsp+D],rax
    mov ecx,[rsp+L_CH]
    cmp ecx,2
    jae .ch_b
    xor ecx,1
.ch_b:
    mov eax,[rsp+L_ORDER]
    bt [rsp+L_ORDERS],eax
    jnc .no_perm
    lea rdx,[rel JVWOrdOff]
    mov eax,[rdx+rax*4]
    mov edx,ecx
    imul edx,[rsp+L_SIZE]
    add eax,edx
    lea rax,[rbx+JVW_LEHMER+rax*4]
    mov [rsp+D+8],rax
.no_perm:
    mov rax,[rsp+L_SCAN]
    mov edx,[rsp+L_SIZE]
    lea rdx,[rax+rdx*4]
    cmp rdx,[rsp+L_SCAN_END]
    ja .unsupported
    mov [rsp+D+16],rax
    mov eax,ecx
    imul eax,[rsp+L_SIZE]
    lea rax,[rbx+JVW_QBLOCK+rax*4]
    mov [rsp+D+24],rax
    lea rax,[rbx+JVW_OSCRATCH]
    mov [rsp+D+32],rax
    mov eax,[rsp+L_SIZE]
    mov [rsp+D+40],eax
    mov dword [rsp+D+44],4096
    lea rcx,[rsp+D]
    call JxlVScatterOrder
    cmp eax,1
    jne .unsupported
    mov eax,[rsp+L_SIZE]
    lea rax,[rax*4]
    add [rsp+L_SCAN],rax
    inc dword [rsp+L_CH]
    cmp dword [rsp+L_CH],3
    jb .scatter
    ; Extract compact DC patch X,Y,B.
    lea rdi,[rbx+JVW_DCPATCH]
    xor r8d,r8d
.dc_ch:
    mov eax,r8d
    imul eax,[rsp+L_N]
    mov ecx,[rsp+L_Y]
    imul ecx,[rsp+L_BW]
    add eax,ecx
    add eax,[rsp+L_X]
    lea rsi,[rbx+JVW_DC+rax*4]
    mov r9d,[rsp+L_BY]
.dc_row:
    mov ecx,[rsp+L_BX]
    rep movsd
    mov eax,[rsp+L_BW]
    sub eax,[rsp+L_BX]
    lea rsi,[rsi+rax*4]
    dec r9d
    jnz .dc_row
    inc r8d
    cmp r8d,3
    jb .dc_ch
    ; tile color ratios from metadata.
    mov eax,[rsp+L_BW]
    add eax,7
    shr eax,3
    mov ecx,[rsp+L_Y]
    shr ecx,3
    imul eax,ecx
    mov ecx,[rsp+L_X]
    shr ecx,3
    add eax,ecx
    cmp eax,[rsp+L_TILES]
    jae .unsupported
    mov ecx,[rbx+JVW_META+rax*4]
    cmp ecx,-128
    jl .unsupported
    cmp ecx,127
    jg .unsupported
    vcvtsi2ss xmm0,xmm0,ecx
    vcvtsi2ss xmm1,xmm1,dword [r14+36]
    vdivss xmm0,xmm0,xmm1
    vaddss xmm0,xmm0,[r14+40]
    vmovss [rsp+L_FX],xmm0
    add eax,[rsp+L_TILES]
    mov ecx,[rbx+JVW_META+rax*4]
    cmp ecx,-128
    jl .unsupported
    cmp ecx,127
    jg .unsupported
    vcvtsi2ss xmm0,xmm0,ecx
    vdivss xmm0,xmm0,xmm1
    vaddss xmm0,xmm0,[r14+44]
    vmovss [rsp+L_FB],xmm0
    ; transform.
    JVW_DESCZERO
    mov eax,[rsp+L_ST]
    mov [rsp+D],eax
    mov eax,[rsp+L_BX]
    mov [rsp+D+4],eax
    mov eax,[rsp+L_BY]
    mov [rsp+D+8],eax
    mov eax,[rsp+L_QF]
    mov [rsp+D+12],eax
    mov eax,[rsp+L_GSCALE]
    mov [rsp+D+16],eax
    lea rdx,[rel JVWScale]
    mov eax,[rbx+24]
    mov eax,[rdx+rax*4]
    mov [rsp+D+20],eax
    mov eax,[rbx+28]
    mov eax,[rdx+rax*4]
    mov [rsp+D+24],eax
    mov eax,[rsp+L_FX]
    mov [rsp+D+28],eax
    mov eax,[rsp+L_FB]
    mov [rsp+D+32],eax
    lea rax,[rbx+JVW_QBLOCK]
    mov [rsp+D+40],rax
    lea rax,[rbx+JVW_DCPATCH]
    mov [rsp+D+48],rax
    lea rax,[rbx+JVW_BLOCKOUT]
    mov [rsp+D+56],rax
    lea rax,[rbx+JVW_BWORK]
    mov [rsp+D+64],rax
    mov eax,[rsp+L_SIZE]
    lea rcx,[rax*2+rax]
    mov [rsp+D+72],rcx
    shr rcx,6
    mov [rsp+D+80],rcx
    lea rax,[rax*8+256]
    mov [rsp+D+88],rax
    lea rcx,[rsp+D]
    call JxlVReconstructBlock
    cmp eax,1
    jne .unsupported
    ; copy each channel physical block to its image offset.
    lea rsi,[rbx+JVW_BLOCKOUT]
    xor r8d,r8d
.image_ch:
    mov eax,r8d
    imul eax,[rsp+L_PIX]
    mov ecx,[rsp+L_Y]
    shl ecx,3
    imul ecx,[rsp+L_W]
    add eax,ecx
    mov ecx,[rsp+L_X]
    shl ecx,3
    add eax,ecx
    lea rdi,[rbx+JVW_IMAGE+rax*4]
    mov r9d,[rsp+L_BY]
    shl r9d,3
.image_row:
    mov ecx,[rsp+L_BX]
    shl ecx,3
    rep movsd
    mov eax,[rsp+L_BX]
    shl eax,3
    neg eax
    add eax,[rsp+L_W]
    lea rdi,[rdi+rax*4]
    dec r9d
    jnz .image_row
    inc r8d
    cmp r8d,3
    jb .image_ch
    inc dword [rsp+L_I]
    mov eax,[rsp+L_GI]
    mov eax,[rbx+JVW_COUNTS+rax*4]
    cmp [rsp+L_I],eax
    jb .block
    mov rax,[rsp+L_SCAN]
    cmp rax,[rsp+L_SCAN_END]
    jne .unsupported
    inc dword [rsp+L_GI]
    mov eax,[rsp+L_GI]
    cmp eax,[rsp+L_NG]
    jb .group
    ; filter buffers alternate
    mov dword [rbp+40],9
    lea rsi,[rbx+JVW_IMAGE]
    lea rdi,[rbx+JVW_FILTER]
    cmp dword [rbx+32],0
    je .epf
    JVW_DESCZERO
    mov eax,[rsp+L_W]
    mov [rsp+D],eax
    mov eax,[rsp+L_H]
    mov [rsp+D+4],eax
    lea rax,[rbx+JVW_IMAGE]
    mov [rsp+D+8],rax
    lea rax,[rbx+JVW_FILTER]
    mov [rsp+D+16],rax
    mov eax,[rsp+L_PIX]
    lea rax,[rax*2+rax]
    mov [rsp+D+24],rax
    lea rcx,[rsp+D]
    call JxlVGaborish
    cmp eax,1
    jne .unsupported
    lea rsi,[rbx+JVW_FILTER]
    lea rdi,[rbx+JVW_IMAGE]
.epf:
    mov [rsp+L_REC],rsi
    mov [rsp+L_SCAN],rdi
    cmp dword [rbx+36],0
    je .rgb
    JVW_DESCZERO
    mov eax,[rsp+L_BW]
    mov [rsp+D],eax
    mov eax,[rsp+L_BH]
    mov [rsp+D+4],eax
    lea rax,[rbx+JVW_QF]
    mov [rsp+D+8],rax
    lea rax,[rbx+JVW_SHARP]
    mov [rsp+D+16],rax
    lea rax,[rbx+JVW_SIGMA]
    mov [rsp+D+24],rax
    mov eax,[rsp+L_N]
    mov [rsp+D+32],rax
    mov eax,[r14]
    mov [rsp+D+40],eax
    lea rcx,[rsp+D]
    call JxlVSigmaOne
    cmp eax,1
    jne .unsupported
    JVW_DESCZERO
    mov eax,[rsp+L_W]
    mov [rsp+D],eax
    mov eax,[rsp+L_H]
    mov [rsp+D+4],eax
    mov rax,[rsp+L_REC]
    mov [rsp+D+8],rax
    mov rax,[rsp+L_SCAN]
    mov [rsp+D+16],rax
    mov eax,[rsp+L_PIX]
    lea rax,[rax*2+rax]
    mov [rsp+D+24],rax
    lea rax,[rbx+JVW_SIGMA]
    mov [rsp+D+32],rax
    mov eax,[rsp+L_N]
    mov [rsp+D+40],rax
    lea rcx,[rsp+D]
    call JxlVEpfOne
    cmp eax,1
    jne .unsupported
    mov rax,[rsp+L_SCAN]
    mov [rsp+L_REC],rax
.rgb:
    mov dword [rbp+40],10
    JVW_DESCZERO
    mov eax,[rsp+L_PIX]
    mov [rsp+D],eax
    mov rax,[rsp+L_REC]
    mov [rsp+D+8],rax
    mov [rsp+D+16],r15
    mov rax,[rbp+8]
    mov [rsp+D+24],rax
    mov eax,[rsp+L_PIX]
    lea rax,[rax*2+rax]
    mov [rsp+D+32],rax
    lea rcx,[rsp+D]
    call JxlVToBgraSDR
    cmp eax,1
    jne .unsupported
    mov dword [rbp+40],0
    mov eax,1
    jmp .done
.work:
    mov eax,3
    jmp .done
.outsmall:
    mov eax,2
    jmp .done
.unsupported:
    mov eax,4
.done:
    add rsp,376
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
