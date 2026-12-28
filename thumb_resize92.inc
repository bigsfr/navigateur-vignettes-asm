; Opaque (no semantic alpha) bilinear row: 4 pixels at once, exact two rounding passes.
; AVX2 manual 4-byte lanes avoid slow gathers; no reads outside selected source pixels.
; Only volatile GPR and XMM0..5; scalar tail handles odd widths.
; rcx src0, rdx src1, r8 xtables, r9 dst, arg5=width, arg6=fy
; Scratch offsets: top horizontal [rsp+0], fy ymm [rsp+32], fy complement [rsp+64]
%macro THUMB_LOAD4_92 3 ; dest XMM, row register, table offset
    mov eax,[r8+r10*4+%3]
    vmovd %1,[%2+rax*4]
    mov eax,[r8+r10*4+%3+4]
    vpinsrd %1,%1,[%2+rax*4],1
    mov eax,[r8+r10*4+%3+8]
    vpinsrd %1,%1,[%2+rax*4],2
    mov eax,[r8+r10*4+%3+12]
    vpinsrd %1,%1,[%2+rax*4],3
%endmacro
ThumbOpaqueRow92:
    sub rsp,96
    mov r11d,[rsp+136]
    mov eax,[rsp+144]
    vmovd xmm0,eax
    vpbroadcastw ymm0,xmm0
    vmovdqu [rsp+32],ymm0
    vpsubw ymm0,ymm0,ymm0
    vpsubw ymm0,ymm0,[rsp+32]
    vpaddw ymm0,ymm0,[ThumbWeight25692]
    vmovdqu [rsp+64],ymm0
    xor r10d,r10d
.loop:
    lea eax,[r10+4]
    cmp eax,r11d
    ja .tail
    ; 4 independent pixels, high bytes of fx discarded only after bounded table.
    vbroadcasti128 ymm5,[r8+r10*4+2048]
    vpshufb ymm5,ymm5,[ThumbWeightShuffle92]
    vmovdqa ymm3,[ThumbWeight25692]
    vpsubw ymm3,ymm3,ymm5
    THUMB_LOAD4_92 xmm2,rcx,0
    THUMB_LOAD4_92 xmm4,rcx,1024
    vpmovzxbw ymm2,xmm2
    vpmovzxbw ymm4,xmm4
    vpmullw ymm2,ymm2,ymm3
    vpmullw ymm4,ymm4,ymm5
    vpaddw ymm2,ymm2,ymm4
    vpaddw ymm2,ymm2,[ThumbRound12892]
    vpsrlw ymm2,ymm2,8
    vmovdqu [rsp],ymm2
    THUMB_LOAD4_92 xmm2,rdx,0
    THUMB_LOAD4_92 xmm4,rdx,1024
    vpmovzxbw ymm2,xmm2
    vpmovzxbw ymm4,xmm4
    vpmullw ymm2,ymm2,ymm3
    vpmullw ymm4,ymm4,ymm5
    vpaddw ymm2,ymm2,ymm4
    vpaddw ymm2,ymm2,[ThumbRound12892]
    vpsrlw ymm2,ymm2,8
    vpmullw ymm2,ymm2,[rsp+32]
    vmovdqu ymm4,[rsp]
    vpmullw ymm4,ymm4,[rsp+64]
    vpaddw ymm2,ymm2,ymm4
    vpaddw ymm2,ymm2,[ThumbRound12892]
    vpsrlw ymm2,ymm2,8
    vpackuswb ymm2,ymm2,ymm2
    vextracti128 xmm0,ymm2,1
    vpunpcklqdq xmm2,xmm2,xmm0
    vpor xmm2,xmm2,[ThumbOpaqueFF92]
    vmovdqu [r9+r10*4],xmm2
    add r10d,4
    jmp .loop
.tail:
    ; Same two rounded interpolation passes, complete edge lane by lane.
    cmp r10d,r11d
    jae .done
    vmovdqu xmm4,[ThumbRound12892]
    vmovdqu xmm5,[rsp+64]
    vpunpcklqdq xmm5,xmm5,[rsp+32]
.scalar:
    mov eax,[r8+r10*4]
    vmovd xmm0,[rcx+rax*4]
    vpinsrd xmm0,xmm0,[rdx+rax*4],1
    mov eax,[r8+r10*4+1024]
    vmovd xmm1,[rcx+rax*4]
    vpinsrd xmm1,xmm1,[rdx+rax*4],1
    vpbroadcastw xmm2,[r8+r10*4+2048]
    vmovdqa xmm3,[ThumbWeight25692]
    vpsubw xmm3,xmm3,xmm2
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    vpmullw xmm0,xmm0,xmm3
    vpmullw xmm1,xmm1,xmm2
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    vpmullw xmm0,xmm0,xmm5
    vpsrldq xmm1,xmm0,8
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
    or eax,0xff000000
    mov [r9+r10*4],eax
    inc r10d
    cmp r10d,r11d
    jb .scalar
.done:
    vzeroupper
    add rsp,96
    ret
%unmacro THUMB_LOAD4_92 3
section .rdata align=32
align 32
ThumbWeight25692: times 16 dw 256
ThumbRound12892: times 16 dw 128
ThumbWeightShuffle92: db 0,128,0,128,0,128,0,128,4,128,4,128,4,128,4,128,8,128,8,128,8,128,8,128,12,128,12,128,12,128,12,128
ThumbOpaqueFF92: times 4 dd 0xff000000
section .text
