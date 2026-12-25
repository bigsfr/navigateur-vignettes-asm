; Reduced DC-only SDR preview, not full VarDCT reconstruction. The AC
; payload is intentionally NOT decoded or validated; the TOC, DC Global
; and all DC groups are bounded/validated. No full-size pixel raster.
; Raw codestream rcx,len rdx,BGRA r8,info r9 (56 bytes):
; srcW/H 0/4, outW/H 8/12, outcap 16, workptr 24, workcap 32,
; need 40, requested max dimension 48, stage 52.
; Returns 1 approximate preview, 2 outcap, 3 workcap, 4 unsupported.
; 8-bit RGB XYB one-pass regular, multiples of 8, max 8192 each and 16M,
; requested 64..256, max source >= 8*thumb, 2..1024 AC groups, <=16 DC.
; 32 Mio scratch, including one reused 16 Mio DC-group workspace.
%define JVT_NEED 0x2000000
%define JVT_P 0x9000
%define JVT_E 0xa000
%define JVT_EWORK 0x10000
%define JVT_MWORK 0x500000
%define JVT_TMP 0x1500000
%define JVT_RAW 0x1600000
%define JVT_DC 0x1900000
%define JVT_SCRATCH 0x1c00000
%define JVT_BGRA 0x1f00000
section .rdata
align 4
JVT65536: dd 65536.0
section .text
%define JT_D 32
%define JT_W 160
%define JT_H 164
%define JT_BW 168
%define JT_BH 172
%define JT_N 176
%define JT_NGX 180
%define JT_GI 184
%define JT_X 188
%define JT_Y 192
%define JT_GW 196
%define JT_GH 200
%define JT_GN 204
%define JT_PREC 208
JxlVarDctThumbDC:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,248
    mov rbp,r9
    mov r12,rcx
    mov r13,rdx
    mov r15,r8
    xor eax,eax
    test rbp,rbp
    jz .done
    mov qword [rbp],0
    mov qword [rbp+8],0
    mov qword [rbp+40],JVT_NEED
    mov dword [rbp+52],1
    test r12,r12
    jz .done
    cmp r13,2
    jb .done
    cmp r13,0x1000000
    ja .unsupported
    cmp word [r12],0x0aff
    jne .unsupported
    cmp dword [rbp+48],64
    jb .unsupported
    cmp dword [rbp+48],256
    ja .unsupported
    mov rbx,[rbp+24]
    test rbx,rbx
    jz .work
    test bl,15
    jnz .work
    cmp qword [rbp+32],JXVH_EXT_SIZE
    jb .work
    mov rcx,r12
    mov rdx,r13
    mov r8,rbx
    mov r9d,JXVH_EXT_SIZE
    call JxlVarDctProbe
    cmp eax,1
    jne .unsupported
    cmp dword [rbx+8],8
    jne .unsupported
    cmp dword [rbx+16],2
    jb .unsupported
    cmp dword [rbx+16],1024
    ja .unsupported
    cmp dword [rbx+20],1
    jb .unsupported
    cmp dword [rbx+20],16
    ja .unsupported
    mov eax,[rbx]
    mov ecx,[rbx+4]
    mov [rbp],eax
    mov [rbp+4],ecx
    mov [rsp+JT_W],eax
    mov [rsp+JT_H],ecx
    mov edx,eax
    or edx,ecx
    test edx,7
    jnz .unsupported
    cmp eax,8
    jb .unsupported
    cmp ecx,8
    jb .unsupported
    mov edx,eax
    cmp edx,ecx
    cmovb edx,ecx
    mov r8d,[rbp+48]
    shl r8d,3
    cmp edx,r8d
    jb .unsupported
    cmp edx,512
    jbe .unsupported
    ; exact aspect floor, same rule as MakeThumb.
    mov r8d,[rbp+48]
    cmp eax,ecx
    jb .portrait
    mov [rbp+8],r8d
    mov eax,ecx
    imul eax,r8d
    xor edx,edx
    div dword [rsp+JT_W]
    test eax,eax
    jnz .height_ok
    inc eax
.height_ok:
    mov [rbp+12],eax
    jmp .cap
.portrait:
    mov [rbp+12],r8d
    imul eax,r8d
    xor edx,edx
    div dword [rsp+JT_H]
    test eax,eax
    jnz .width_ok
    inc eax
.width_ok:
    mov [rbp+8],eax
.cap:
    mov eax,[rbp+8]
    imul eax,[rbp+12]
    shl eax,2
    test r15,r15
    jz .outsmall
    cmp [rbp+16],rax
    jb .outsmall
    cmp qword [rbp+32],JVT_NEED
    jb .work
    mov eax,[rsp+JT_W]
    shr eax,3
    mov [rsp+JT_BW],eax
    add eax,255
    shr eax,8
    mov [rsp+JT_NGX],eax
    mov eax,[rsp+JT_H]
    shr eax,3
    mov [rsp+JT_BH],eax
    imul eax,[rsp+JT_BW]
    cmp eax,262144
    ja .unsupported
    mov [rsp+JT_N],eax
    ; Global DC prefix; can reuse TOC entropy workspace now.
    mov dword [rbp+52],2
    mov rdx,[rbx+64]
    add rdx,r12
    mov r8,[rbx+72]
    lea rcx,[rbx+JVT_E]
    call JxlE_InitReader
    test eax,eax
    jnz .unsupported
    lea rcx,[rbx+JVT_E]
    lea rdx,[rbx+JVT_EWORK]
    mov r8d,0x400000
    call JxlE_SetWork
    lea rcx,[rbx+JVT_E]
    lea rdx,[rbx+JVT_P]
    mov r8d,2880
    call JxlVdcGlobalPrefix
    test eax,eax
    jnz .unsupported
    lea r14,[rbx+JVT_P]
    mov dword [rsp+JT_GI],0
.group:
    mov dword [rbp+52],3
    mov eax,[rsp+JT_GI]
    xor edx,edx
    div dword [rsp+JT_NGX]
    shl eax,8
    shl edx,8
    mov [rsp+JT_X],edx
    mov [rsp+JT_Y],eax
    mov ecx,[rsp+JT_BW]
    sub ecx,edx
    jbe .unsupported
    mov edx,256
    cmp ecx,edx
    cmova ecx,edx
    mov [rsp+JT_GW],ecx
    mov eax,[rsp+JT_BH]
    sub eax,[rsp+JT_Y]
    jbe .unsupported
    cmp eax,edx
    cmova eax,edx
    mov [rsp+JT_GH],eax
    imul eax,ecx
    mov [rsp+JT_GN],eax
    lea rdi,[rsp+JT_D]
    xor eax,eax
    mov ecx,12
    rep stosq
    mov rax,[rbx+64]
    add rax,r12
    mov [rsp+JT_D],rax
    mov rax,[rbx+72]
    mov [rsp+JT_D+8],rax
    mov rax,[r14+56]
    mov [rsp+JT_D+16],rax
    mov eax,[rsp+JT_GI]
    inc eax
    shl eax,4
    lea rax,[rbx+64+rax]
    mov rcx,[rax]
    add rcx,r12
    mov [rsp+JT_D+24],rcx
    mov rax,[rax+8]
    mov [rsp+JT_D+32],rax
    mov eax,[rsp+JT_GW]
    mov [rsp+JT_D+40],eax
    mov eax,[rsp+JT_GH]
    mov [rsp+JT_D+44],eax
    lea rax,[rbx+JVT_TMP]
    mov [rsp+JT_D+48],rax
    mov eax,[rsp+JT_GN]
    lea rax,[rax*2+rax]
    mov [rsp+JT_D+56],rax
    lea rax,[rbx+JVT_MWORK]
    mov [rsp+JT_D+64],rax
    mov qword [rsp+JT_D+72],0x1000000
    lea rcx,[rsp+JT_D]
    mov edx,[rsp+JT_GI]
    call JxlVdcGroupIndexed
    cmp eax,1
    jne .unsupported
    mov eax,[rsp+JT_D+80]
    cmp eax,3
    ja .unsupported
    cmp dword [rsp+JT_GI],0
    je .precision
    cmp eax,[rsp+JT_PREC]
    jne .unsupported
.precision:
    mov [rsp+JT_PREC],eax
    mov rax,[rsp+JT_D+88]
    mov rdx,[rsp+JT_D+32]
    shl rdx,3
    cmp rax,rdx
    jae .unsupported
    ; Bound DC integer magnitude before float arithmetic.
    mov ecx,[rsp+JT_GN]
    lea ecx,[ecx*2+ecx]
    lea rsi,[rbx+JVT_TMP]
.check_dc:
    mov eax,[rsi]
    cmp eax,-131072
    jl .unsupported
    cmp eax,131072
    jg .unsupported
    add rsi,4
    dec ecx
    jnz .check_dc
    ; Copy group planar DC samples to a common 1/8-scale grid.
    lea rsi,[rbx+JVT_TMP]
    xor r8d,r8d
.copy_ch:
    mov eax,r8d
    imul eax,[rsp+JT_N]
    mov ecx,[rsp+JT_Y]
    imul ecx,[rsp+JT_BW]
    add eax,ecx
    add eax,[rsp+JT_X]
    lea rdi,[rbx+JVT_RAW+rax*4]
    mov r9d,[rsp+JT_GH]
.copy_row:
    mov ecx,[rsp+JT_GW]
    rep movsd
    mov eax,[rsp+JT_BW]
    sub eax,[rsp+JT_GW]
    lea rdi,[rdi+rax*4]
    dec r9d
    jnz .copy_row
    inc r8d
    cmp r8d,3
    jb .copy_ch
    inc dword [rsp+JT_GI]
    mov eax,[rsp+JT_GI]
    cmp eax,[rbx+20]
    jb .group
    ; DC dequantization and adaptive smoothing across group boundaries.
    mov dword [rbp+52],4
    lea rdi,[rsp+JT_D]
    xor eax,eax
    mov ecx,12
    rep stosq
    mov eax,[rsp+JT_BW]
    mov [rsp+JT_D],eax
    mov eax,[rsp+JT_BH]
    mov [rsp+JT_D+4],eax
    lea rax,[rbx+JVT_RAW]
    mov [rsp+JT_D+8],rax
    lea rax,[rbx+JVT_DC]
    mov [rsp+JT_D+16],rax
    lea rax,[rbx+JVT_SCRATCH]
    mov [rsp+JT_D+24],rax
    mov eax,[rsp+JT_N]
    lea rax,[rax*2+rax]
    mov [rsp+JT_D+32],rax
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,dword [r14]
    vmovss xmm1,[rel JVT65536]
    vdivss xmm1,xmm1,xmm0
    vcvtsi2ss xmm0,xmm0,dword [r14+4]
    vdivss xmm1,xmm1,xmm0
    vmulss xmm0,xmm1,[r14+8]
    vmovss [rsp+JT_D+40],xmm0
    vmulss xmm0,xmm1,[r14+12]
    vmovss [rsp+JT_D+44],xmm0
    vmulss xmm0,xmm1,[r14+16]
    vmovss [rsp+JT_D+48],xmm0
    vcvtsi2ss xmm2,xmm2,dword [r14+36]
    vcvtsi2ss xmm0,xmm0,dword [r14+48]
    vdivss xmm0,xmm0,xmm2
    vaddss xmm0,xmm0,[r14+40]
    vmovss [rsp+JT_D+52],xmm0
    vcvtsi2ss xmm0,xmm0,dword [r14+52]
    vdivss xmm0,xmm0,xmm2
    vaddss xmm0,xmm0,[r14+44]
    vmovss [rsp+JT_D+56],xmm0
    mov ecx,[rsp+JT_PREC]
    neg ecx
    add ecx,127
    shl ecx,23
    mov [rsp+JT_D+60],ecx
    lea rcx,[rsp+JT_D]
    call JxlVDcPlanes
    cmp eax,1
    jne .unsupported
    mov dword [rbp+52],5
    mov eax,[rsp+JT_N]
    mov [rsp+JT_D],eax
    lea rcx,[rbx+JVT_DC]
    mov [rsp+JT_D+8],rcx
    lea rcx,[rbx+JVT_BGRA]
    mov [rsp+JT_D+16],rcx
    lea rcx,[rax*4]
    mov [rsp+JT_D+24],rcx
    lea rax,[rax*2+rax]
    mov [rsp+JT_D+32],rax
    lea rcx,[rsp+JT_D]
    call JxlVToBgraSDR
    cmp eax,1
    jne .unsupported
    ; Area resampling from the small sRGB grid into exact requested box.
    mov dword [rbp+52],6
    mov eax,[rsp+JT_BW]
    mov [rsp+JT_D],eax
    mov eax,[rsp+JT_BH]
    mov [rsp+JT_D+4],eax
    mov eax,[rbp+8]
    mov [rsp+JT_D+8],eax
    mov eax,[rbp+12]
    mov [rsp+JT_D+12],eax
    lea rax,[rbx+JVT_BGRA]
    mov [rsp+JT_D+16],rax
    mov [rsp+JT_D+24],r15
    lea rcx,[rsp+JT_D]
    call JxlVAreaScaleBgra
    cmp eax,1
    jne .unsupported
    mov dword [rbp+52],0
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
    add rsp,248
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; rcx descriptor: source grid W/H @0/4, destination W/H @8/12,
; distinct BGRA source/destination pointers @16/24. Caller validated
; capacities. Integer area-overlap weights, sRGB component averaging.
JxlVAreaScaleBgra:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,96
    mov rbp,rcx
    mov r12d,[rbp]
    mov r13d,[rbp+4]
    mov r14d,[rbp+8]
    mov r15d,[rbp+12]
    test r12d,r12d
    jz .bad
    test r13d,r13d
    jz .bad
    test r14d,r14d
    jz .bad
    test r15d,r15d
    jz .bad
    cmp r12d,1024
    ja .bad
    cmp r13d,1024
    ja .bad
    cmp r14d,r12d
    ja .bad
    cmp r15d,r13d
    ja .bad
    mov rsi,[rbp+16]
    mov rdi,[rbp+24]
    test rsi,rsi
    jz .bad
    test rdi,rdi
    jz .bad
    mov ebx,r12d
    imul ebx,r13d
    mov dword [rsp],0 ; y destination
.dy:
    mov eax,[rsp]
    imul eax,r13d
    mov [rsp+8],eax ; y start numerator
    add eax,r13d
    mov [rsp+12],eax ; y end numerator
    mov eax,[rsp+8]
    xor edx,edx
    div r15d
    mov [rsp+16],eax ; start src y
    mov dword [rsp+4],0 ; x destination
.dx:
    mov eax,[rsp+4]
    imul eax,r12d
    mov [rsp+20],eax ; x start numerator
    add eax,r12d
    mov [rsp+24],eax ; x end numerator
    mov eax,[rsp+20]
    xor edx,edx
    div r14d
    mov [rsp+28],eax ; start src x
    mov dword [rsp+32],0 ; sum B
    mov dword [rsp+36],0 ; sum G
    mov dword [rsp+40],0 ; sum R
    mov eax,[rsp+16]
    mov [rsp+44],eax ; current source y
.sy:
    mov eax,[rsp+44]
    imul eax,r15d
    cmp eax,[rsp+12]
    jae .average
    mov ecx,eax
    add eax,r15d
    cmp eax,[rsp+12]
    cmova eax,[rsp+12]
    cmp ecx,[rsp+8]
    cmovb ecx,[rsp+8]
    sub eax,ecx
    mov [rsp+48],eax ; y weight
    mov eax,[rsp+44]
    imul eax,r12d
    lea r10,[rsi+rax*4]
    mov r11d,[rsp+28]
.sx:
    mov eax,r11d
    imul eax,r14d
    cmp eax,[rsp+24]
    jae .sy_next
    mov ecx,eax
    add eax,r14d
    cmp eax,[rsp+24]
    cmova eax,[rsp+24]
    cmp ecx,[rsp+20]
    cmovb ecx,[rsp+20]
    sub eax,ecx
    imul eax,[rsp+48]
    mov ecx,eax
    movzx edx,byte [r10+r11*4]
    imul edx,ecx
    add [rsp+32],edx
    movzx edx,byte [r10+r11*4+1]
    imul edx,ecx
    add [rsp+36],edx
    movzx edx,byte [r10+r11*4+2]
    imul edx,ecx
    add [rsp+40],edx
    inc r11d
    jmp .sx
.sy_next:
    inc dword [rsp+44]
    jmp .sy
.average:
    mov ecx,ebx
    shr ecx,1
    mov eax,[rsp+32]
    add eax,ecx
    xor edx,edx
    div ebx
    mov [rdi],al
    mov eax,[rsp+36]
    add eax,ecx
    xor edx,edx
    div ebx
    mov [rdi+1],al
    mov eax,[rsp+40]
    add eax,ecx
    xor edx,edx
    div ebx
    mov [rdi+2],al
    mov byte [rdi+3],255
    add rdi,4
    inc dword [rsp+4]
    cmp [rsp+4],r14d
    jb .dx
    inc dword [rsp]
    cmp [rsp],r15d
    jb .dy
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    add rsp,96
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret
