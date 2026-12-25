; Experimental native VarDCT reconstruction kernels, default matrices.
; Only strategies needed for current 8-bit RGB XYB sample are enabled.
; Input raw coarse DC must already have been dequantized and smoothed.
; Win64 descriptor:
; +0 strategy u32, +4 physical block width in 8x8 units, +8 height
; +12 qf u32, +16 scale (65536/global_scale) f32,
; +20 x multipler, +24 b multiplier, +28 color X ratio, +32 B ratio,
; +40 ptr quantized int32[3*64*w*h] canonical X,Y,B,
; +48 ptr DC float[3*w*h] physical X,Y,B,
; +56 ptr output float[3*64*w*h] physical X,Y,B,
; +64 ptr scratch float[8*64*w*h+256],
; +72 coeff/output element cap (each), +80 DC element cap,
; +88 scratch cap in elements.
; Output valid only if return 1, discard on 0. Caller supplies disjoint regions.
section .text
JxlVReconstructBlock:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,168
    vmovups [rsp+136],xmm6
    vmovups [rsp+152],xmm7
    mov rbp,rcx
    xor eax,eax
    test rbp,rbp
    jz .done
    mov r12d,[rbp+4]
    mov r13d,[rbp+8]
    cmp r12d,1
    jb .bad
    cmp r12d,8
    ja .bad
    cmp r13d,1
    jb .bad
    cmp r13d,8
    ja .bad
    mov r14d,r12d
    imul r14d,r13d
    shl r14d,6
    mov r15d,r12d
    cmp r15d,r13d
    cmovb r15d,r13d
    shl r15d,3                 ; canonical width
    mov eax,r12d
    cmp eax,r13d
    cmova eax,r13d
    shl eax,3
    mov [rsp+40],eax           ; canonical height
    mov eax,r14d
    lea rax,[rax*2+rax]
    cmp [rbp+72],rax
    jb .bad
    mov eax,r12d
    imul eax,r13d
    lea rax,[rax*2+rax]
    cmp [rbp+80],rax
    jb .bad
    mov eax,r14d
    lea rax,[rax*8+256]
    cmp [rbp+88],rax
    jb .bad
    cmp dword [rbp+12],1
    jb .bad
    cmp dword [rbp+12],256
    ja .bad
    mov eax,[rbp]
    lea rdx,[rel JVRQuant0]
    cmp eax,0
    je .one
    lea rdx,[rel JVRQuant2]
    cmp eax,2
    je .one
    lea rdx,[rel JVRQuant12]
    cmp eax,12
    je .one
    cmp eax,13
    je .one
    lea rdx,[rel JVRQuant5]
    cmp eax,5
    je .square4
    lea rdx,[rel JVRQuant6]
    cmp eax,6
    je .rect2v
    cmp eax,7
    je .rect2h
    lea rdx,[rel JVRQuant10]
    cmp eax,10
    je .rect4v
    cmp eax,11
    je .rect4h
    lea rdx,[rel JVRQuant18]
    cmp eax,18
    je .square8
    lea rdx,[rel JVRQuant19]
    cmp eax,19
    je .rect8v
    cmp eax,20
    je .rect8h
    jmp .bad
.one:
    cmp r12d,1
    jne .bad
    cmp r13d,1
    jne .bad
    jmp .shape_ok
.square4:
    cmp r12d,4
    jne .bad
    cmp r13d,4
    jne .bad
    jmp .shape_ok
.rect2v:
    cmp r12d,1
    jne .bad
    cmp r13d,2
    jne .bad
    jmp .shape_ok
.rect2h:
    cmp r12d,2
    jne .bad
    cmp r13d,1
    jne .bad
    jmp .shape_ok
.rect4v:
    cmp r12d,2
    jne .bad
    cmp r13d,4
    jne .bad
    jmp .shape_ok
.rect4h:
    cmp r12d,4
    jne .bad
    cmp r13d,2
    jne .bad
    jmp .shape_ok
.square8:
    cmp r12d,8
    jne .bad
    cmp r13d,8
    jne .bad
    jmp .shape_ok
.rect8v:
    cmp r12d,4
    jne .bad
    cmp r13d,8
    jne .bad
    jmp .shape_ok
.rect8h:
    cmp r12d,8
    jne .bad
    cmp r13d,4
    jne .bad
.shape_ok:
    mov [rsp+48],rdx           ; weights
    mov rsi,[rbp+40]
    mov rbx,[rbp+64]
    test rsi,rsi
    jz .bad
    test rbx,rbx
    jz .bad
    cmp qword [rbp+48],0
    je .bad
    cmp qword [rbp+56],0
    je .bad
    ; shared scale and three bias multipliers
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,dword [rbp+12]
    vmovss xmm1,[rbp+16]
    vdivss xmm1,xmm1,xmm0
    vmulss xmm0,xmm1,[rbp+20]
    vmovss [rsp+56],xmm0
    vmovss [rsp+60],xmm1
    vmulss xmm0,xmm1,[rbp+24]
    vmovss [rsp+64],xmm0
    xor edi,edi
.dequant_ch:
    mov eax,edi
    imul eax,r14d
    lea r8,[rsi+rax*4]
    lea r9,[rbx+rax*4]
    mov rdx,[rsp+48]
    lea rdx,[rdx+rax*4]
    xor ecx,ecx
    vbroadcastss ymm6,[rsp+56+rdi*4]
    lea rax,[rel JVRBias]
    vbroadcastss ymm7,[rax+rdi*4]
    vbroadcastss ymm3,[rel JVRBiasNumer]
    vpbroadcastd ymm4,[rel JVRIntOne]
.dequant_loop:
    vmovdqu ymm0,[r8+rcx*4]
    vpabsd ymm1,ymm0
    vpcmpeqd ymm2,ymm1,ymm4
    vcvtdq2ps ymm0,ymm0
    vpmaxsd ymm1,ymm1,ymm4
    vcvtdq2ps ymm1,ymm1
    ; q==0: subtraction must be zero; q positive or negative
    vdivps ymm5,ymm3,ymm1
    vandps ymm1,ymm0,[rel JVRSignMask]
    vxorps ymm5,ymm5,ymm1
    vsubps ymm5,ymm0,ymm5
    vmulps ymm1,ymm0,ymm7
    vblendvps ymm5,ymm5,ymm1,ymm2
    vxorps ymm1,ymm1,ymm1
    vcmpps ymm2,ymm0,ymm1,0
    vblendvps ymm5,ymm5,ymm1,ymm2
    vmulps ymm5,ymm5,[rdx+rcx*4]
    vmulps ymm5,ymm5,ymm6
    vmovups [r9+rcx*4],ymm5
    add ecx,8
    cmp ecx,r14d
    jb .dequant_loop
    inc edi
    cmp edi,3
    jb .dequant_ch
    lea r8,[rbx+r14*4]        ; Y
    lea r9,[r8+r14*4]         ; B
    vbroadcastss ymm3,[rbp+28]
    vbroadcastss ymm4,[rbp+32]
    xor ecx,ecx
.cfl:
    vmovups ymm0,[r8+rcx*4]
    vmovups ymm1,[rbx+rcx*4]
    vmovups ymm2,[r9+rcx*4]
    vfmadd231ps ymm1,ymm0,ymm3
    vfmadd231ps ymm2,ymm0,ymm4
    vmovups [rbx+rcx*4],ymm1
    vmovups [r9+rcx*4],ymm2
    add ecx,8
    cmp ecx,r14d
    jb .cfl
    vzeroupper
    ; per-channel inverse transform, using physical orientation.
    xor edi,edi
.ch:
    mov [rsp+68],edi
    mov eax,edi
    imul eax,r14d
    lea rsi,[rbx+rax*4]        ; canonical coeff plane
    mov rdx,[rbp+56]
    lea rdx,[rdx+rax*4]
    mov [rsp+72],rdx           ; physical output pointer
    mov eax,edi
    imul eax,r12d
    imul eax,r13d
    mov rdx,[rbp+48]
    lea rdx,[rdx+rax*4]
    mov [rsp+80],rdx           ; DC patch
    lea rax,[r14*2+r14]
    lea rdi,[rbx+rax*4]        ; transposed/physical coeff scratch
    mov [rsp+88],rdi
    mov eax,[rbp]
    cmp eax,2
    je .special2
    cmp eax,12
    je .special_rect
    cmp eax,13
    je .special_rect
    ; copy canonical => physical when rows>=columns, transpose incl square
    cmp r13d,r12d
    jb .copy_direct
    xor r8d,r8d
.transpose_y:
    xor r9d,r9d
.transpose_x:
    mov eax,r9d
    imul eax,r15d
    add eax,r8d
    mov edx,[rsi+rax*4]
    mov eax,r8d
    imul eax,[rsp+40]
    add eax,r9d
    mov [rdi+rax*4],edx
    inc r9d
    cmp r9d,[rsp+40]
    jb .transpose_x
    inc r8d
    cmp r8d,r15d
    jb .transpose_y
    jmp .llf
.copy_direct:
    mov ecx,r14d
    rep movsd
.llf:
    ; use compact precomputed LLF forward transform matrices
    mov eax,r12d
    call JVRLfPtr
    mov [rsp+96],rax
    mov eax,r13d
    call JVRLfPtr
    mov [rsp+104],rax
    xor r8d,r8d                ; frequency y
.llf_y:
    xor r9d,r9d                ; frequency x
.llf_x:
    vxorps xmm0,xmm0,xmm0
    xor r10d,r10d              ; spatial y
.llf_sy:
    mov eax,r8d
    imul eax,r13d
    add eax,r10d
    mov rdx,[rsp+104]
    vmovss xmm1,[rdx+rax*4]
    xor r11d,r11d              ; spatial x
.llf_sx:
    mov eax,r9d
    imul eax,r12d
    add eax,r11d
    mov rdx,[rsp+96]
    vmulss xmm2,xmm1,[rdx+rax*4]
    mov eax,r10d
    imul eax,r12d
    add eax,r11d
    mov rdx,[rsp+80]
    vfmadd231ss xmm0,xmm2,[rdx+rax*4]
    inc r11d
    cmp r11d,r12d
    jb .llf_sx
    inc r10d
    cmp r10d,r13d
    jb .llf_sy
    mov eax,r8d
    imul eax,r12d
    shl eax,3
    add eax,r9d
    mov rdx,[rsp+88]
    vmovss [rdx+rax*4],xmm0
    inc r9d
    cmp r9d,r12d
    jb .llf_x
    inc r8d
    cmp r8d,r13d
    jb .llf_y
    ; scalar-separable or AVX dot transform kernel, dims pixels
    mov ecx,r12d
    shl ecx,3
    mov edx,r13d
    shl edx,3
    mov r8,[rsp+88]
    mov r9,[rsp+72]
    lea rax,[r8+r14*4]
    mov [rsp+32],rax
    call JVRIDCT
    jmp .channel_done
.special2:
    mov rdi,[rsp+88]
    mov ecx,64
    rep movsd
    mov rdi,[rsp+88]
    mov rdx,[rsp+80]
    mov eax,[rdx]
    mov [rdi],eax
    mov r8,rdi
    lea r9,[rdi+256]
    call JVRDCT2
    mov rsi,r8
    mov rdi,[rsp+72]
    mov ecx,64
    rep movsd
    jmp .channel_done
.special_rect:
    ; canonical frequency interleaving into two independent 4x8 blocks.
    mov rdx,[rsp+80]
    vmovss xmm0,[rdx]
    vmovss xmm1,[rsi+32]
    vaddss xmm2,xmm0,xmm1
    vsubss xmm3,xmm0,xmm1
    vmovss [rsp+112],xmm2
    vmovss [rsp+116],xmm3
    mov [rsp+120],rsi
    mov dword [rsp+128],0
.rect_loop:
    mov rdi,[rsp+88]
    mov rsi,[rsp+120]
    mov eax,[rsp+128]
    shl eax,5
    add rsi,rax
    mov edx,4
.rect_rows:
    mov ecx,8
    rep movsd
    add rsi,32
    dec edx
    jnz .rect_rows
    mov r8,[rsp+88]
    mov eax,[rsp+128]
    mov edx,[rsp+112+rax*4]
    mov [r8],edx
    cmp dword [rbp],13
    jne .rect_normal
    ; transpose 4 rows x 8 columns into physical 8 x 4.
    lea rdi,[r8+256]
    xor r10d,r10d
.rt_y:
    xor r11d,r11d
.rt_x:
    mov eax,r11d
    shl eax,3
    add eax,r10d
    mov edx,[r8+rax*4]
    mov eax,r10d
    shl eax,2
    add eax,r11d
    mov [rdi+rax*4],edx
    inc r11d
    cmp r11d,4
    jb .rt_x
    inc r10d
    cmp r10d,8
    jb .rt_y
    mov r8,rdi
    mov ecx,4
    mov edx,8
    jmp .rect_idct
.rect_normal:
    mov ecx,8
    mov edx,4
.rect_idct:
    mov r9,[rsp+88]
    lea r9,[r9+512]
    lea rax,[r9+128]
    mov [rsp+32],rax
    call JVRIDCT
    mov rsi,[rsp+88]
    add rsi,512
    mov rdi,[rsp+72]
    mov eax,[rsp+128]
    cmp dword [rbp],13
    jne .rect_vertical
    shl eax,4
    add rdi,rax
    mov edx,8
.rect_copy_h:
    mov ecx,4
    rep movsd
    add rdi,16
    dec edx
    jnz .rect_copy_h
    jmp .rect_next
.rect_vertical:
    shl eax,7
    add rdi,rax
    mov ecx,32
    rep movsd
.rect_next:
    inc dword [rsp+128]
    cmp dword [rsp+128],2
    jb .rect_loop
.channel_done:
    mov edi,[rsp+68]
    inc edi
    cmp edi,3
    jb .ch
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    vmovups xmm6,[rsp+136]
    vmovups xmm7,[rsp+152]
    add rsp,168
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; table pointer internal, eax=axis
JVRLfPtr:
    mov ecx,eax
    lea rax,[rel JVRLf1]
    cmp ecx,1
    je .done
    lea rax,[rel JVRLf2]
    cmp ecx,2
    je .done
    lea rax,[rel JVRLf4]
    cmp ecx,4
    je .done
    lea rax,[rel JVRLf8]
.done:
    ret

; Internal IDCT: width ecx, height edx, input r8, output r9,
; transpose scratch [rsp+40] at entry. All disjoint, dimensions
; 4/8/16/32/64. Uses scalar dot with FMA to avoid 4-wide tail.
JVRIDCT:
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,24
    mov r12d,ecx
    mov r13d,edx
    mov r14,r8
    mov r15,r9
    mov rbx,[rsp+128]
    mov eax,r12d
    call JVRCosPtr
    mov [rsp],rax
    xor ebp,ebp
.row:
    xor esi,esi
.x:
    mov rdi,[rsp]
    mov eax,esi
    imul eax,r12d
    lea rdi,[rdi+rax*4]
    mov eax,ebp
    imul eax,r12d
    lea rdx,[r14+rax*4]
    xor ecx,ecx
    vxorps xmm0,xmm0,xmm0
.dot1:
    vmovss xmm1,[rdx+rcx*4]
    vfmadd231ss xmm0,xmm1,[rdi+rcx*4]
    inc ecx
    cmp ecx,r12d
    jb .dot1
    mov eax,esi
    imul eax,r13d
    add eax,ebp
    vmovss [rbx+rax*4],xmm0
    inc esi
    cmp esi,r12d
    jb .x
    inc ebp
    cmp ebp,r13d
    jb .row
    mov eax,r13d
    call JVRCosPtr
    mov [rsp],rax
    xor ebp,ebp
.col:
    xor esi,esi
.y:
    mov rdi,[rsp]
    mov eax,esi
    imul eax,r13d
    lea rdi,[rdi+rax*4]
    mov eax,ebp
    imul eax,r13d
    lea rdx,[rbx+rax*4]
    xor ecx,ecx
    vxorps xmm0,xmm0,xmm0
.dot2:
    vmovss xmm1,[rdx+rcx*4]
    vfmadd231ss xmm0,xmm1,[rdi+rcx*4]
    inc ecx
    cmp ecx,r13d
    jb .dot2
    mov eax,esi
    imul eax,r12d
    add eax,ebp
    vmovss [r15+rax*4],xmm0
    inc esi
    cmp esi,r13d
    jb .y
    inc ebp
    cmp ebp,r12d
    jb .col
    add rsp,24
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    ret
JVRCosPtr:
    mov ecx,eax
    lea rax,[rel JVRCos4]
    cmp ecx,4
    je .done
    lea rax,[rel JVRCos8]
    cmp ecx,8
    je .done
    lea rax,[rel JVRCos16]
    cmp ecx,16
    je .done
    lea rax,[rel JVRCos32]
    cmp ecx,32
    je .done
    lea rax,[rel JVRCos64]
.done:
    ret

; 8x8 iterative 2x2 inverse, input/output r8, scratch r9 (64 floats)
JVRDCT2:
    mov ecx,1
.level:
    xor r10d,r10d
.y:
    xor r11d,r11d
.x:
    mov eax,r10d
    shl eax,3
    add eax,r11d
    lea rdx,[r8+rax*4]
    vmovss xmm0,[rdx]
    vmovss xmm1,[rdx+rcx*4]
    mov eax,ecx
    shl eax,5
    vmovss xmm2,[rdx+rax]
    add rdx,rax
    vmovss xmm3,[rdx+rcx*4]
    vaddss xmm4,xmm0,xmm1
    vsubss xmm5,xmm0,xmm1
    vaddss xmm0,xmm2,xmm3
    vsubss xmm1,xmm2,xmm3
    mov eax,r10d
    shl eax,4
    lea eax,[rax+r11*2]
    vaddss xmm2,xmm4,xmm0
    vmovss [r9+rax*4],xmm2
    vsubss xmm2,xmm4,xmm0
    vmovss [r9+rax*4+4],xmm2
    vaddss xmm2,xmm5,xmm1
    vmovss [r9+rax*4+32],xmm2
    vsubss xmm2,xmm5,xmm1
    vmovss [r9+rax*4+36],xmm2
    inc r11d
    cmp r11d,ecx
    jb .x
    inc r10d
    cmp r10d,ecx
    jb .y
    shl ecx,1
    xor r10d,r10d
.copy_y:
    xor r11d,r11d
.copy_x:
    mov eax,r10d
    shl eax,3
    add eax,r11d
    mov edx,[r9+rax*4]
    mov [r8+rax*4],edx
    inc r11d
    cmp r11d,ecx
    jb .copy_x
    inc r10d
    cmp r10d,ecx
    jb .copy_y
    cmp ecx,8
    jb .level
    ret

section .rdata
align 32
JVRBias: dd 0.945349926692846,0.929945501082514,0.950064896662656
JVRBiasNumer: dd 0.145
JVRIntOne: dd 1
align 32
JVRSignMask: times 8 dd 0x80000000
%include "jxl_vardct_pixel_tables.inc"
