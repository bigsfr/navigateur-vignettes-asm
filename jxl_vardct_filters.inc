; Experimental VarDCT SDR processing. All pointers and buffers disjoint,
; caller supplies exact dimensions/capacities. No allocations.
; JxlVDcPlanes(rcx descriptor):
; width,height (8x8 block units) @0/4, raw int32[Y,X,B] @8,
; output float[X,Y,B] @16, scratch same size @24, element cap each @32,
; DC scale factors (before extra precision) X,Y,B @40/44/48,
; DC X/B color ratios @52/56, reciprocal extra precision @60.
; Dequantization and adaptive luma/chroma smoothing, return 1/0.
section .text
JxlVDcPlanes:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,72
    mov rbp,rcx
    xor eax,eax
    test rbp,rbp
    jz .done
    mov r12d,[rbp]
    mov r13d,[rbp+4]
    test r12d,r12d
    jz .bad
    test r13d,r13d
    jz .bad
    cmp r12d,1024
    ja .bad
    cmp r13d,1024
    ja .bad
    mov r14d,r12d
    imul r14d,r13d
    lea rax,[r14*2+r14]
    cmp [rbp+32],rax
    jb .bad
    mov rsi,[rbp+8]
    mov rdi,[rbp+16]
    mov rbx,[rbp+24]
    test rsi,rsi
    jz .bad
    test rdi,rdi
    jz .bad
    test rbx,rbx
    jz .bad
    vmovss xmm3,[rbp+60]
    vmulss xmm0,xmm3,[rbp+40]
    vmovss [rsp+32],xmm0
    vmulss xmm0,xmm3,[rbp+44]
    vmovss [rsp+36],xmm0
    vmulss xmm0,xmm3,[rbp+48]
    vmovss [rsp+40],xmm0
    lea r8,[rsi+r14*4]           ; raw X
    lea r9,[r8+r14*4]            ; raw B
    lea r10,[rbx+r14*4]          ; dequant Y
    lea r11,[r10+r14*4]          ; dequant B
    xor ecx,ecx
    cmp r14d,8
    jb .decode
.decode8:
    vcvtdq2ps ymm0,[rsi+rcx*4]
    vbroadcastss ymm3,[rsp+36]
    vmulps ymm0,ymm0,ymm3
    vmovups [r10+rcx*4],ymm0
    vcvtdq2ps ymm1,[r8+rcx*4]
    vbroadcastss ymm3,[rsp+32]
    vmulps ymm1,ymm1,ymm3
    vbroadcastss ymm4,[rbp+52]
    vfmadd231ps ymm1,ymm0,ymm4
    vmovups [rbx+rcx*4],ymm1
    vcvtdq2ps ymm1,[r9+rcx*4]
    vbroadcastss ymm3,[rsp+40]
    vmulps ymm1,ymm1,ymm3
    vbroadcastss ymm4,[rbp+56]
    vfmadd231ps ymm1,ymm0,ymm4
    vmovups [r11+rcx*4],ymm1
    add ecx,8
    lea eax,[rcx+8]
    cmp eax,r14d
    jbe .decode8
    vzeroupper
    cmp ecx,r14d
    jae .decodedc
.decode:
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,dword [rsi+rcx*4]
    vmulss xmm0,xmm0,[rsp+36]
    vmovss [r10+rcx*4],xmm0
    vxorps xmm1,xmm1,xmm1
    vcvtsi2ss xmm1,xmm1,dword [r8+rcx*4]
    vmulss xmm1,xmm1,[rsp+32]
    vfmadd231ss xmm1,xmm0,[rbp+52]
    vmovss [rbx+rcx*4],xmm1
    vxorps xmm1,xmm1,xmm1
    vcvtsi2ss xmm1,xmm1,dword [r9+rcx*4]
    vmulss xmm1,xmm1,[rsp+40]
    vfmadd231ss xmm1,xmm0,[rbp+56]
    vmovss [r11+rcx*4],xmm1
    inc ecx
    cmp ecx,r14d
    jb .decode
.decodedc:
    mov rsi,rbx
    mov rdi,[rbp+16]
    lea ecx,[r14*2+r14]
    rep movsd
    cmp r12d,2
    jbe .ok
    cmp r13d,2
    jbe .ok
    mov dword [rsp+44],1       ; y
.smooth_y:
    mov dword [rsp+48],1       ; x
.smooth_x:
    mov eax,[rsp+44]
    imul eax,r12d
    add eax,[rsp+48]
    mov r15d,eax
    xor ecx,ecx
    vmovss xmm3,[rel JVFHalf]
    mov [rsp+52],ecx
    mov rsi,rbx
.smooth_ch:
    lea r8,[rsi+r15*4]
    mov r9d,r12d
    neg r9
    vmovss xmm0,[r8]
    vmulss xmm0,xmm0,[rel JVFDC0]
    vmovss xmm1,[r8-4]
    vaddss xmm1,xmm1,[r8+4]
    vaddss xmm1,xmm1,[r8+r12*4]
    vaddss xmm1,xmm1,[r8+r9*4]
    vfmadd231ss xmm0,xmm1,[rel JVFDC1]
    vmovss xmm1,[r8+r12*4-4]
    vaddss xmm1,xmm1,[r8+r12*4+4]
    vaddss xmm1,xmm1,[r8+r9*4-4]
    vaddss xmm1,xmm1,[r8+r9*4+4]
    vfmadd231ss xmm0,xmm1,[rel JVFDC2]
    mov eax,[rsp+52]
    vmovss [rsp+56+rax*4],xmm0
    vsubss xmm1,xmm0,[r8]
    vandps xmm1,xmm1,[rel JVFAbs]
    vdivss xmm1,xmm1,[rbp+40+rax*4]
    vmaxss xmm3,xmm3,xmm1
    lea rsi,[rsi+r14*4]
    inc dword [rsp+52]
    cmp dword [rsp+52],3
    jb .smooth_ch
    vmulss xmm3,xmm3,[rel JVFFour]
    vmovss xmm4,[rel JVFThree]
    vsubss xmm4,xmm4,xmm3
    vxorps xmm0,xmm0,xmm0
    vmaxss xmm4,xmm4,xmm0
    xor ecx,ecx
    mov rsi,rbx
    mov rdi,[rbp+16]
.write_ch:
    vmovss xmm0,[rsp+56+rcx*4]
    vsubss xmm0,xmm0,[rsi+r15*4]
    vfmadd213ss xmm0,xmm4,[rsi+r15*4]
    vmovss [rdi+r15*4],xmm0
    lea rsi,[rsi+r14*4]
    lea rdi,[rdi+r14*4]
    inc ecx
    cmp ecx,3
    jb .write_ch
    inc dword [rsp+48]
    mov eax,r12d
    dec eax
    cmp [rsp+48],eax
    jb .smooth_x
    inc dword [rsp+44]
    mov eax,r13d
    dec eax
    cmp [rsp+44],eax
    jb .smooth_y
.ok:
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    add rsp,72
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; Shared image filter descriptor: width,height @0/4, planar
; float input @8, planar output @16, element cap each @24,
; inverse sigma float per 8x8 block @32 for EPF1, count @40.
; JxlVGaborish performs default 3x3; JxlVEpfOne performs default EPF1.
; Dimensions padded to multiples of 8, max 8192 per axis, <=16M px.
JxlVGaborish:
    xor edx,edx
    jmp JVFImageFilter
JxlVEpfOne:
    mov edx,1
JVFImageFilter:
    push rbp
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,200
    mov rbp,rcx
    mov [rsp+32],edx
    xor eax,eax
    test rbp,rbp
    jz .done
    mov r12d,[rbp]
    mov r13d,[rbp+4]
    cmp r12d,8
    jb .bad
    cmp r13d,8
    jb .bad
    cmp r12d,8192
    ja .bad
    cmp r13d,8192
    ja .bad
    mov eax,r12d
    or eax,r13d
    test eax,7
    jnz .bad
    mov r14d,r12d
    imul r14d,r13d
    cmp r14d,16777216
    ja .bad
    lea rax,[r14*2+r14]
    cmp [rbp+24],rax
    jb .bad
    mov rbx,[rbp+8]
    mov rdi,[rbp+16]
    test rbx,rbx
    jz .bad
    test rdi,rdi
    jz .bad
    cmp dword [rsp+32],0
    je .start
    cmp qword [rbp+32],0
    je .bad
    mov eax,r14d
    shr eax,6
    cmp [rbp+40],rax
    jb .bad
.start:
    mov dword [rsp+36],0        ; y
.y:
    mov dword [rsp+40],0        ; x
.x:
    ; indices for mirrored 5x5 footprint
    xor r8d,r8d
.iy:
    mov eax,[rsp+36]
    lea eax,[rax+r8-2]
    test eax,eax
    jns .iy_hi
    not eax
.iy_hi:
    cmp eax,r13d
    jb .iy_ok
    neg eax
    lea eax,[rax+r13*2-1]
.iy_ok:
    imul eax,r12d
    mov r10d,eax
    xor r9d,r9d
.ix:
    mov eax,[rsp+40]
    lea eax,[rax+r9-2]
    test eax,eax
    jns .ix_hi
    not eax
.ix_hi:
    cmp eax,r12d
    jb .ix_ok
    neg eax
    lea eax,[rax+r12*2-1]
.ix_ok:
    add eax,r10d
    lea edx,[r8*4+r8]
    add edx,r9d
    mov [rsp+64+rdx*4],eax
    inc r9d
    cmp r9d,5
    jb .ix
    inc r8d
    cmp r8d,5
    jb .iy
    mov r15d,[rsp+64+12*4]
    cmp dword [rsp+32],0
    jne .epf
    mov rsi,rbx
    mov rdi,[rbp+16]
    xor ecx,ecx
.gab_ch:
    vmovss xmm0,[rsi+r15*4]
    vmulss xmm0,xmm0,[rel JVFGab0]
    mov eax,[rsp+64+7*4]
    vmovss xmm1,[rsi+rax*4]
    mov eax,[rsp+64+11*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    mov eax,[rsp+64+13*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    mov eax,[rsp+64+17*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    vfmadd231ss xmm0,xmm1,[rel JVFGab1]
    mov eax,[rsp+64+6*4]
    vmovss xmm1,[rsi+rax*4]
    mov eax,[rsp+64+8*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    mov eax,[rsp+64+16*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    mov eax,[rsp+64+18*4]
    vaddss xmm1,xmm1,[rsi+rax*4]
    vfmadd231ss xmm0,xmm1,[rel JVFGab2]
    vmovss [rdi+r15*4],xmm0
    lea rsi,[rsi+r14*4]
    lea rdi,[rdi+r14*4]
    inc ecx
    cmp ecx,3
    jb .gab_ch
    jmp .pixel_done
.epf:
    mov eax,[rsp+36]
    shr eax,3
    mov ecx,r12d
    shr ecx,3
    imul eax,ecx
    mov ecx,[rsp+40]
    shr ecx,3
    add eax,ecx
    mov rdx,[rbp+32]
    vmovss xmm0,[rdx+rax*4]
    vcomiss xmm0,[rel JVFMinSigma]
    jb .identity
    vmulss xmm0,xmm0,[rel JVFEPFScale]
    mov eax,[rsp+36]
    and eax,7
    jz .border
    cmp eax,7
    je .border
    mov eax,[rsp+40]
    and eax,7
    jz .border
    cmp eax,7
    jne .sigma
.border:
    vmulss xmm0,xmm0,[rel JVFTwoThird]
.sigma:
    vmovss [rsp+44],xmm0
    vmovss xmm0,[rel JVFOne]
    vmovss [rsp+48],xmm0       ; total weight
    vmovss xmm0,[rbx+r15*4]
    vmovss [rsp+164],xmm0
    lea rsi,[rbx+r14*4]
    vmovss xmm0,[rsi+r15*4]
    vmovss [rsp+168],xmm0
    lea rsi,[rsi+r14*4]
    vmovss xmm0,[rsi+r15*4]
    vmovss [rsp+172],xmm0
    mov dword [rsp+52],0       ; neighbor index
.neighbor:
    lea rax,[rel JVFCrossOffsets]
    mov ecx,[rsp+52]
    mov edx,[rax+rcx*4]
    mov [rsp+56],edx
    vxorps xmm2,xmm2,xmm2       ; weighted SAD sum
    xor r8d,r8d
    mov rsi,rbx
.sad_ch:
    vxorps xmm1,xmm1,xmm1
    xor r9d,r9d
.sad:
    lea rax,[rel JVFCross]
    mov ecx,[rax+r9*4]
    mov eax,[rsp+64+rcx*4]
    add ecx,[rsp+56]
    mov edx,[rsp+64+rcx*4]
    vmovss xmm0,[rsi+rax*4]
    vsubss xmm0,xmm0,[rsi+rdx*4]
    vandps xmm0,xmm0,[rel JVFAbs]
    vaddss xmm1,xmm1,xmm0
    inc r9d
    cmp r9d,5
    jb .sad
    lea rax,[rel JVFChScale]
    vfmadd231ss xmm2,xmm1,[rax+r8*4]
    lea rsi,[rsi+r14*4]
    inc r8d
    cmp r8d,3
    jb .sad_ch
    vmovss xmm0,[rel JVFOne]
    vfmadd231ss xmm0,xmm2,[rsp+44]
    vxorps xmm1,xmm1,xmm1
    vmaxss xmm0,xmm0,xmm1
    vmovss xmm1,[rsp+48]
    vaddss xmm1,xmm1,xmm0
    vmovss [rsp+48],xmm1
    mov ecx,[rsp+56]
    add ecx,12
    mov eax,[rsp+64+rcx*4]
    mov rsi,rbx
    xor ecx,ecx
.add_ch:
    vmovss xmm1,[rsp+164+rcx*4]
    vfmadd231ss xmm1,xmm0,[rsi+rax*4]
    vmovss [rsp+164+rcx*4],xmm1
    lea rsi,[rsi+r14*4]
    inc ecx
    cmp ecx,3
    jb .add_ch
    inc dword [rsp+52]
    cmp dword [rsp+52],4
    jb .neighbor
    mov rdi,[rbp+16]
    xor ecx,ecx
.epf_store:
    vmovss xmm0,[rsp+164+rcx*4]
    vdivss xmm0,xmm0,[rsp+48]
    vmovss [rdi+r15*4],xmm0
    lea rdi,[rdi+r14*4]
    inc ecx
    cmp ecx,3
    jb .epf_store
    jmp .pixel_done
.identity:
    mov rsi,rbx
    mov rdi,[rbp+16]
    xor ecx,ecx
.id_ch:
    mov eax,[rsi+r15*4]
    mov [rdi+r15*4],eax
    lea rsi,[rsi+r14*4]
    lea rdi,[rdi+r14*4]
    inc ecx
    cmp ecx,3
    jb .id_ch
.pixel_done:
    inc dword [rsp+40]
    cmp [rsp+40],r12d
    jb .x
    inc dword [rsp+36]
    cmp [rsp+36],r13d
    jb .y
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    add rsp,200
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    pop rbp
    ret

; JxlVSigmaOne(width,height in block units from descriptor @0/4,
; quantized field u32 @8, sharpness u8 @16, output f32 @24,
; element cap each @32, global_scale u32 @40).
; Quantization field expanded across each transform by caller.
JxlVSigmaOne:
    test rcx,rcx
    jz .bad
    mov eax,[rcx]
    mov edx,[rcx+4]
    test eax,eax
    jz .bad
    test edx,edx
    jz .bad
    cmp eax,1024
    ja .bad
    cmp edx,1024
    ja .bad
    imul eax,edx
    cmp [rcx+32],rax
    jb .bad
    cmp dword [rcx+40],1
    jb .bad
    mov r8,[rcx+8]
    mov r9,[rcx+16]
    mov r10,[rcx+24]
    test r8,r8
    jz .bad
    test r9,r9
    jz .bad
    test r10,r10
    jz .bad
    vxorps xmm4,xmm4,xmm4
    vcvtsi2ss xmm4,xmm4,dword [rcx+40]
    vmulss xmm4,xmm4,[rel JVFInvScale]
    vmulss xmm4,xmm4,[rel JVFInvSigmaNum]
    mov r11d,eax
    xor edx,edx
.loop:
    mov eax,[r8+rdx*4]
    cmp eax,1
    jb .bad
    cmp eax,256
    ja .bad
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,eax
    vmulss xmm0,xmm0,xmm4
    vmovss xmm1,[rel JVFQuantMul]
    vdivss xmm1,xmm1,xmm0
    movzx eax,byte [r9+rdx]
    cmp eax,7
    ja .bad
    vxorps xmm0,xmm0,xmm0
    vcvtsi2ss xmm0,xmm0,eax
    vmulss xmm0,xmm0,[rel JVFInv7]
    vmulss xmm1,xmm1,xmm0
    vminss xmm1,xmm1,[rel JVFSigmaFloor]
    vmovss xmm0,[rel JVFOne]
    vdivss xmm0,xmm0,xmm1
    vmovss [r10+rdx*4],xmm0
    inc edx
    cmp edx,r11d
    jb .loop
    mov eax,1
    ret
.bad:
    xor eax,eax
    ret

; JxlVToBgraSDR(rcx descriptor): pixel count u32 @0,
; planar X,Y,B float input ptr @8, BGRA output ptr @16,
; output capacity bytes @24, input element capacity @32.
; Correct B coordinate: intensity encoded in B, not residual.
JxlVToBgraSDR:
    push rbx
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    sub rsp,112
    vmovups [rsp+48],xmm6
    vmovups [rsp+64],xmm7
    vmovups [rsp+80],xmm8
    vmovups [rsp+96],xmm9
    xor eax,eax
    test rcx,rcx
    jz .done
    mov r12d,[rcx]
    test r12d,r12d
    jz .bad
    cmp r12d,16777216
    ja .bad
    mov eax,r12d
    shl rax,2
    cmp [rcx+24],rax
    jb .bad
    lea rax,[r12*2+r12]
    cmp [rcx+32],rax
    jb .bad
    mov rbx,[rcx+8]
    mov rdi,[rcx+16]
    test rbx,rbx
    jz .bad
    test rdi,rdi
    jz .bad
    lea r13,[rbx+r12*4]
    lea r14,[r13+r12*4]
    xor esi,esi
    cmp r12d,8
    jb .pixel
.pixel8:
    vmovups ymm0,[rbx+rsi*4]
    vmovups ymm1,[r13+rsi*4]
    vmovups ymm2,[r14+rsi*4]
    vaddps ymm6,ymm1,ymm0
    vsubps ymm7,ymm1,ymm0
    vbroadcastss ymm5,[rel JVFBiasRoot]
    vaddps ymm6,ymm6,ymm5
    vaddps ymm7,ymm7,ymm5
    vaddps ymm8,ymm2,ymm5
    vbroadcastss ymm5,[rel JVFBias]
    vmulps ymm0,ymm6,ymm6
    vmulps ymm6,ymm0,ymm6
    vsubps ymm6,ymm6,ymm5
    vmulps ymm0,ymm7,ymm7
    vmulps ymm7,ymm0,ymm7
    vsubps ymm7,ymm7,ymm5
    vmulps ymm0,ymm8,ymm8
    vmulps ymm8,ymm0,ymm8
    vsubps ymm8,ymm8,ymm5
%macro JVF_COL8 1
    vbroadcastss ymm0,[rel JVFMatrix+%1*12]
    vmulps ymm0,ymm0,ymm6
    vbroadcastss ymm1,[rel JVFMatrix+%1*12+4]
    vfmadd231ps ymm0,ymm7,ymm1
    vbroadcastss ymm1,[rel JVFMatrix+%1*12+8]
    vfmadd231ps ymm0,ymm8,ymm1
    call JVFSrgbThreshold8
%endmacro
    JVF_COL8 0
    vpslld ymm9,ymm0,16
    JVF_COL8 1
    vpslld ymm0,ymm0,8
    vpor ymm9,ymm9,ymm0
    JVF_COL8 2
    vpor ymm9,ymm9,ymm0
    mov eax,0xff000000
    vmovd xmm0,eax
    vpbroadcastd ymm0,xmm0
    vpor ymm9,ymm9,ymm0
    vmovdqu [rdi+rsi*4],ymm9
    add esi,8
    lea eax,[rsi+8]
    cmp eax,r12d
    jbe .pixel8
    vzeroupper
    cmp esi,r12d
    jae .ok
.pixel:
    vmovss xmm0,[rbx+rsi*4]
    vmovss xmm1,[r13+rsi*4]
    vmovss xmm2,[r14+rsi*4]
    vaddss xmm3,xmm1,xmm0
    vsubss xmm4,xmm1,xmm0
    vaddss xmm3,xmm3,[rel JVFBiasRoot]
    vaddss xmm4,xmm4,[rel JVFBiasRoot]
    vaddss xmm2,xmm2,[rel JVFBiasRoot]
    vmulss xmm0,xmm3,xmm3
    vmulss xmm0,xmm0,xmm3
    vsubss xmm0,xmm0,[rel JVFBias]
    vmulss xmm1,xmm4,xmm4
    vmulss xmm1,xmm1,xmm4
    vsubss xmm1,xmm1,[rel JVFBias]
    vmulss xmm3,xmm2,xmm2
    vmulss xmm3,xmm3,xmm2
    vsubss xmm3,xmm3,[rel JVFBias]
    vmovss [rsp+32],xmm0
    vmovss [rsp+36],xmm1
    vmovss [rsp+40],xmm3
    xor r15d,r15d
.channel:
    lea rdx,[rel JVFMatrix]
    lea eax,[r15*2+r15]
    lea rdx,[rdx+rax*4]
    vmovss xmm0,[rsp+32]
    vmulss xmm0,xmm0,[rdx]
    vmovss xmm1,[rsp+36]
    vfmadd231ss xmm0,xmm1,[rdx+4]
    vmovss xmm1,[rsp+40]
    vfmadd231ss xmm0,xmm1,[rdx+8]
    call JVFSrgbThreshold
    mov ecx,2
    sub ecx,r15d
    lea rdx,[rdi+rsi*4]
    mov [rdx+rcx],al
    inc r15d
    cmp r15d,3
    jb .channel
    mov byte [rdi+rsi*4+3],255
    inc esi
    cmp esi,r12d
    jb .pixel
.ok:
    mov eax,1
    jmp .done
.bad:
    xor eax,eax
.done:
    vmovups xmm6,[rsp+48]
    vmovups xmm7,[rsp+64]
    vmovups xmm8,[rsp+80]
    vmovups xmm9,[rsp+96]
    vzeroupper
    add rsp,112
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbx
    ret
 ; Eight parallel exact lower bounds on the same 255 float thresholds.
; All intervals have 256 candidate values initially; exactly 8 halving
; steps, final midpoint never >254. Ordered GE matches scalar VCOMISS
; (unordered/NaN takes lower branch). Preserve YMM6..9 used by caller.
JVFSrgbThreshold8:
    vpxor ymm1,ymm1,ymm1
    vpcmpeqd ymm2,ymm2,ymm2
    vpsrld ymm2,ymm2,24         ; high 255
    lea rdx,[rel JVFThresholds]
    mov ecx,8
.loop:
    vpaddd ymm3,ymm1,ymm2
    vpsrld ymm3,ymm3,1
    vpcmpeqd ymm4,ymm4,ymm4
    vgatherdps ymm5,[rdx+ymm3*4],ymm4
    vcmpps ymm4,ymm0,ymm5,0x1d ; ordered >= threshold
    vpblendvb ymm2,ymm3,ymm2,ymm4
    vpcmpeqd ymm5,ymm5,ymm5
    vpsrld ymm5,ymm5,31
    vpaddd ymm3,ymm3,ymm5
    vpblendvb ymm1,ymm1,ymm3,ymm4
    dec ecx
    jnz .loop
    vmovdqa ymm0,ymm1
    ret

JVFSrgbThreshold:
    xor eax,eax
    mov ecx,255
    lea rdx,[rel JVFThresholds]
.find:
    cmp eax,ecx
    jae .done
    lea r8d,[rax+rcx]
    shr r8d,1
    vcomiss xmm0,[rdx+r8*4]
    jb .lower
    lea eax,[r8+1]
    jmp .find
.lower:
    mov ecx,r8d
    jmp .find
.done:
    ret

section .rdata
align 16
JVFAbs: times 4 dd 0x7fffffff
JVFHalf: dd 0.5
JVFThree: dd 3.0
JVFFour: dd 4.0
JVFOne: dd 1.0
JVFDC0: dd 0.0522627353232412
JVFDC1: dd 0.20345139757231578
JVFDC2: dd 0.0334829185968739
JVFGab0: dd 0.586279030528413
JVFGab1: dd 0.0675214773461621
JVFGab2: dd 0.0359087650217345
JVFMinSigma: dd -3.9052429175126997
JVFEPFScale: dd 1.65
JVFTwoThird: dd 0.6666666666666667
JVFChScale: dd 40.0,5.0,3.5
JVFCrossOffsets: dd -5,-1,1,5
JVFCross: dd 12,7,11,13,17
JVFInvScale: dd 0.0000152587890625
JVFInvSigmaNum: dd -1.1715728752538099024
JVFQuantMul: dd 0.46
JVFInv7: dd 0.14285714285714285
JVFSigmaFloor: dd -0.0001
JVFBias: dd 0.0037930732552754493
JVFBiasRoot: dd 0.15595420054924863
JVFMatrix: dd 11.031566901960783,-9.866943921568629,-0.16462299647058826
           dd -3.254147380392157,4.418770392156863,-0.16462299647058826
           dd -3.6588512862745097,2.7129230470588235,1.9459282392156863
JVFThresholds:
    dd 0.000151763491774419
    dd 0.000455290475323256
    dd 0.000758817458872094
    dd 0.00106234444242093
    dd 0.00136587142596977
    dd 0.00166939840951861
    dd 0.00197292539306744
    dd 0.00227645237661628
    dd 0.00257997936016512
    dd 0.00288350634371396
    dd 0.00318830090443053
    dd 0.00350925934958123
    dd 0.00384831493309643
    dd 0.00420574803010495
    dd 0.00458183274052838
    dd 0.00497683725027402
    dd 0.00539102415980638
    dd 0.0058246507840409
    dd 0.00627796942691411
    dd 0.00675122763349862
    dd 0.00724466842212892
    dd 0.00775853049866786
    dd 0.00829304845476233
    dd 0.0088484529516985
    dd 0.00942497089126609
    dd 0.010022825574869
    dd 0.0106422368519736
    dd 0.0112834212588583
    dd 0.0119465921485221
    dd 0.0126319598125119
    dd 0.013339731595349
    dd 0.0140701120021645
    dd 0.0148233028000864
    dd 0.0155995031138733
    dd 0.0163989095162337
    dd 0.0172217161132341
    dd 0.0180681146251564
    dd 0.0189382944631341
    dd 0.0198324428018669
    dd 0.0207507446486855
    dd 0.0216933829092162
    dd 0.0226605384498721
    dd 0.0236523901573795
    dd 0.024669114995532
    dd 0.0257108880593458
    dd 0.0267778826267798
    dd 0.0278702702081693
    dd 0.02898822059351
    dd 0.0301319018977209
    dd 0.0313014806040029
    dd 0.0324971216054022
    dd 0.0337189882446811
    dd 0.0349672423525879
    dd 0.0362420442846164
    dd 0.0375435529563331
    dd 0.0388719258773516
    dd 0.0402273191840218
    dd 0.0416098876709029
    dd 0.0430197848210794
    dd 0.0444571628353809
    dd 0.0459221726605575
    dd 0.0474149640164628
    dd 0.048935685422293
    dd 0.0504844842219249
    dd 0.0520615066083972
    dd 0.0536668976475734
    dd 0.0553008013010239
    dd 0.0569633604481629
    dd 0.0586547169076735
    dd 0.0603750114582508
    dd 0.0621243838586947
    dd 0.0639029728673792
    dd 0.0657109162611246
    dd 0.067548350853498
    dd 0.0694154125125661
    dd 0.0713122361781214
    dd 0.0732389558784054
    dd 0.0751957047463467
    dd 0.0771826150353343
    dd 0.079199818134545
    dd 0.0812474445838404
    dd 0.0833256240882516
    dd 0.085434485532067
    dd 0.0875741569925368
    dd 0.0897447657532106
    dd 0.0919464383169198
    dd 0.0941793004184184
    dd 0.096443477036695
    dd 0.0987390924069669
    dd 0.101066270032368
    dd 0.10342513269534
    dd 0.105815802468743
    dd 0.108238400726681
    dd 0.110693048155074
    dd 0.11317986476196
    dd 0.11569896988756
    dd 0.118250482214093
    dd 0.120834519775366
    dd 0.123451199966132
    dd 0.126100639551239
    dd 0.128782954674559
    dd 0.13149826086772
    dd 0.134246673058637
    dd 0.137028305579851
    dd 0.139843272176685
    dd 0.142691686015218
    dd 0.145573659690086
    dd 0.148489305232109
    dd 0.151438734115763
    dd 0.154422057266483
    dd 0.157439385067819
    dd 0.160490827368434
    dd 0.163576493488963
    dd 0.16669649222873
    dd 0.169850931872321
    dd 0.173039920196027
    dd 0.176263564474162
    dd 0.179521971485248
    dd 0.182815247518073
    dd 0.186143498377646
    dd 0.189506829391014
    dd 0.192905345412985
    dd 0.196339150831727
    dd 0.199808349574269
    dd 0.203313045111891
    dd 0.206853340465415
    dd 0.2104293382104
    dd 0.214041140482233
    dd 0.217688848981132
    dd 0.221372564977059
    dd 0.225092389314533
    dd 0.228848422417369
    dd 0.232640764293325
    dd 0.236469514538663
    dd 0.24033477234264
    dd 0.244236636491908
    dd 0.248175205374846
    dd 0.252150576985809
    dd 0.256162848929314
    dd 0.260212118424143
    dd 0.264298482307387
    dd 0.268422037038408
    dd 0.272582878702754
    dd 0.276781103015985
    dd 0.28101680532746
    dd 0.285290080624039
    dd 0.289601023533742
    dd 0.29394972832934
    dd 0.298336288931885
    dd 0.302760798914193
    dd 0.307223351504266
    dd 0.311724039588655
    dd 0.316262955715779
    dd 0.320840192099184
    dd 0.325455840620759
    dd 0.330109992833897
    dd 0.334802739966603
    dd 0.339534172924568
    dd 0.344304382294183
    dd 0.349113458345511
    dd 0.353961491035221
    dd 0.358848570009467
    dd 0.363774784606735
    dd 0.368740223860638
    dd 0.373744976502679
    dd 0.378789130964966
    dd 0.383872775382893
    dd 0.388995997597778
    dd 0.39415888515947
    dd 0.399361525328905
    dd 0.404604005080645
    dd 0.409886411105363
    dd 0.415208829812302
    dd 0.420571347331702
    dd 0.425974049517184
    dd 0.431417021948112
    dd 0.436900349931913
    dd 0.44242411850637
    dd 0.447988412441883
    dd 0.453593316243702
    dd 0.459238914154121
    dd 0.464925290154655
    dd 0.470652527968179
    dd 0.476420711061041
    dd 0.482229922645147
    dd 0.488080245680021
    dd 0.493971762874833
    dd 0.499904556690408
    dd 0.5058787093412
    dd 0.511894302797247
    dd 0.517951418786101
    dd 0.524050138794729
    dd 0.530190544071392
    dd 0.536372715627504
    dd 0.54259673423946
    dd 0.548862680450449
    dd 0.555170634572239
    dd 0.561520676686942
    dd 0.567912886648757
    dd 0.574347344085692
    dd 0.580824128401262
    dd 0.587343318776174
    dd 0.593904994169981
    dd 0.600509233322725
    dd 0.607156114756556
    dd 0.613845716777331
    dd 0.620578117476199
    dd 0.627353394731159
    dd 0.634171626208609
    dd 0.641032889364869
    dd 0.647937261447692
    dd 0.654884819497753
    dd 0.661875640350122
    dd 0.668909800635726
    dd 0.675987376782781
    dd 0.683108445018222
    dd 0.690273081369109
    dd 0.697481361664016
    dd 0.704733361534411
    dd 0.71202915641601
    dd 0.719368821550131
    dd 0.726752431985017
    dd 0.734180062577154
    dd 0.741651787992573
    dd 0.749167682708136
    dd 0.756727821012807
    dd 0.764332277008915
    dd 0.771981124613393
    dd 0.779674437559017
    dd 0.787412289395617
    dd 0.79519475349129
    dd 0.803021903033587
    dd 0.810893811030693
    dd 0.8188105503126
    dd 0.826772193532254
    dd 0.834778813166706
    dd 0.842830481518237
    dd 0.850927270715481
    dd 0.85906925271453
    dd 0.867256499300034
    dd 0.875489082086282
    dd 0.883767072518277
    dd 0.892090541872801
    dd 0.900459561259465
    dd 0.908874201621752
    dd 0.917334533738044
    dd 0.925840628222649
    dd 0.934392555526807
    dd 0.94299038593969
    dd 0.951634189589397
    dd 0.960324036443927
    dd 0.969059996312159
    dd 0.977842138844804
    dd 0.986670533535366
    dd 0.995545249721078
