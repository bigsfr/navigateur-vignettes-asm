; JPEG XL regular VarDCT, flags zero, RGB XYB. Include after jxl_entropy.inc.
; Win64: rcx=&initialized JxlEState at bit zero of bounded DC Global section,
; rdx=separate output, r8=size (>=2880). Caller supplies normal entropy scratch.
; Return standard JXLE status (zero=prefix parsed, NEVER pixels). Discard entire
; output and reader on error. No allocation, no I/O, no writes beyond output.
; Output u32 scale@0, quant_dc@4, 3 float weights@8, DC context count@20,
; qf bins@24, map bytes@28, distinct contexts@32, color factor@36,
; float X/B bases@40/44, signed DC X/B@48/52, next bit offset u64@56.
; threshold counts x/y/b/qf at 64; thresholds s32[3][16],u32[16] at 80;
; resolved map bytes at 336 (max 39*64); >=2880 bytes.
section .rdata
align 4
jvdScale: dd 11,1,11,2049,12,4097,16,8193
jvdQdc: dd 0,16,5,1,8,1,16,1
jvdDCThresh: dd 4,0,8,16,16,272,32,65808
jvdQFThresh: dd 2,0,3,4,5,12,8,44
jvdColor: dd 0,84,0,256,8,2,16,258
jvdMap: db 0,1,2,2,3,3,4,5,6,6,6,6,6
        times 2 db 7,8,9,9,10,11,12,13,14,14,14,14,14
section .text
%macro JVD_FUNC 1
    mov rcx,rbx
    call %1
    test eax,eax
    jnz .done
%endmacro
%macro JVD_BITS 1
    mov edx,%1
    JVD_FUNC JxlEi_ReadBits
%endmacro
%macro JVD_DIST 1
    lea rdx,[rel %1]
    JVD_FUNC JxlEi_U32Dist
%endmacro
JxlVdcGlobalPrefix:
    test rcx,rcx
    jz .badarg
    test rdx,rdx
    jz .badarg
    cmp r8,2880
    jb .badarg
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,544                 ; 32 shadow, 512 entropy descriptor
    mov rbx,rcx
    mov r12,rdx
    mov rdi,r12
    xor eax,eax
    mov ecx,360
    rep stosq
    cmp qword [rbx+JXLE_ST_BITPOS],0
    jne .invalid
    JVD_BITS 1
    test edx,edx
    jz .weights
    mov dword [r12+8],0x39800000 ; 1/4096
    mov dword [r12+12],0x3b000000 ; 1/512
    mov dword [r12+16],0x3b800000 ; 1/256
    jmp .scale
.weights:
    xor esi,esi
.weights_loop:
    JVD_FUNC JxlEi_F16
    test edx,0x8000
    jnz .invalid
    cmp edx,22                   ; half * 2^-7 >= 1e-8
    jb .invalid
    vmovd xmm0,edx
    vcvtph2ps xmm0,xmm0
    mov eax,0x3c000000           ; 1/128
    vmovd xmm1,eax
    vmulss xmm0,xmm0,xmm1
    vmovss [r12+8+4*rsi],xmm0
    inc esi
    cmp esi,3
    jb .weights_loop
.scale:
    JVD_DIST jvdScale
    mov [r12],edx
    JVD_DIST jvdQdc
    mov [r12+4],edx
    JVD_BITS 1
    test edx,edx
    jz .custom_map
    mov dword [r12+20],1
    mov dword [r12+24],1
    mov dword [r12+28],39
    mov dword [r12+32],15
    lea rsi,[rel jvdMap]
    lea rdi,[r12+336]
    mov ecx,39
    rep movsb
    jmp .color
.custom_map:
    xor r13d,r13d
    mov r14d,1
.count:
    JVD_BITS 4
    mov [r12+64+4*r13],edx
    mov r15d,edx
    inc edx
    imul r14d,edx
    cmp r14d,64
    ja .invalid
    cmp r13d,3
    je .q_bins
    mov [r12+20],r14d
    jmp .thresholds
.q_bins:
    mov [r12+24],edx
.thresholds:
    mov edi,r13d
    shl edi,6
    lea rdi,[r12+80+rdi]
    test r15d,r15d
    jz .next
.tloop:
    cmp r13d,3
    je .qval
    JVD_DIST jvdDCThresh
    ; inverse zigzag
    mov eax,edx
    and eax,1
    neg eax
    shr edx,1
    xor edx,eax
    jmp .tstore
.qval:
    JVD_DIST jvdQFThresh
    inc edx
.tstore:
    mov [rdi],edx
    add rdi,4
    dec r15d
    jnz .tloop
.next:
    inc r13d
    cmp r13d,4
    jb .count
    imul r14d,39
    mov [r12+28],r14d
    lea rdi,[rsp+32]
    mov ecx,64
    xor eax,eax
    rep stosq
    lea rdx,[rsp+32]
    mov [rdx+JXLE_CD_TOTAL_CTX],r14d
    mov r8d,r14d
    JVD_FUNC JxlEi_ContextMap
    mov eax,[rsp+32+JXLE_CD_NUM_CLUST]
    cmp eax,16
    ja .invalid
    mov [r12+32],eax
    mov rsi,[rsp+32+JXLE_CD_CTX_MAP]
    mov ecx,r14d
    lea rdi,[r12+336]
    rep movsb
.color:
    JVD_BITS 1
    test edx,edx
    jz .custom_color
    mov dword [r12+36],84
    mov dword [r12+44],0x3f800000
    jmp .end
.custom_color:
    JVD_DIST jvdColor
    mov [r12+36],edx
    xor esi,esi
.cloop:
    JVD_FUNC JxlEi_F16
    mov eax,edx
    and eax,0x7fff
    cmp eax,0x4400               ; abs <= 4
    ja .invalid
    vmovd xmm0,edx
    vcvtph2ps xmm0,xmm0
    vmovss [r12+40+4*rsi],xmm0
    inc esi
    cmp esi,2
    jb .cloop
    JVD_BITS 8
    sub edx,128
    mov [r12+48],edx
    JVD_BITS 8
    sub edx,128
    mov [r12+52],edx
.end:
    mov rax,[rbx+JXLE_ST_BITPOS]
    mov [r12+56],rax
    xor eax,eax
    jmp .done
.invalid:
    mov eax,JXLE_INVALID
.done:
    add rsp,544
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
.badarg:
    mov eax,JXLE_WORK
    ret
