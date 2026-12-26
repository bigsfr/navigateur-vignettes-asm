; Display-only transparency: four pixels per AVX2 register, 8 px squares.
; Source BGRA (straight alpha) is never modified. The opaque path merely
; tests alpha in 8-pixel batches and returns the original pointer.
section .data
align 32
checkerAlphaMask dd 0xff000000
checkerAlpha4 dd 0xff000000,0xff000000,0xff000000,0xff000000
checkerShuffle db 3,3,3,3,7,7,7,7,11,11,11,11,15,15,15,15
checker255 dw 255
checker127 dw 127
checkerOne dw 1
section .bss
alignb 64
checkerDisplay resb WORKER_STORAGE*262144 ; one exclusive output buffer per decoder worker
section .text

; ThumbCheckerBgra(rcx=src, edx=w, r8d=h, r9=dst) -> pointer src or dst.
; Requires 1..256 dimensions and dst capacity w*h*4, no alias.
; Alpha proof is required from caller; never call for reserved A byte.
ThumbCheckerBgra:
    mov eax,edx
    imul eax,r8d
    xor r10d,r10d
    vpbroadcastd ymm5,[checkerAlphaMask]
.scan:
    lea r11d,[r10+8]
    cmp r11d,eax
    ja .scantail
    vmovdqu ymm0,[rcx+r10*4]
    vptest ymm0,ymm5              ; CF=1 when every selected alpha bit is 1
    jnc .blend
    add r10d,8
    jmp .scan
.scantail:
    cmp r10d,eax
    jae .opaque
    cmp byte [rcx+r10*4+3],255
    jne .blend
    inc r10d
    jmp .scantail
.opaque:
    mov rax,rcx
    vzeroupper
    ret
.blend:
    push r9
    xor r10d,r10d                 ; y
    vpbroadcastw ymm4,[checker255]
    vpbroadcastw ymm5,[checker127]
.row:
    xor r11d,r11d                 ; x
.pix:
    mov eax,r10d
    xor eax,r11d
    shr eax,3
    and eax,1
    imul eax,48
    add eax,176                  ; gray 176/224
    vmovd xmm2,eax
    vpbroadcastw ymm2,xmm2
    lea eax,[r11+4]
    cmp eax,edx
    ja .single
    vmovdqu xmm0,[rcx]
    mov eax,4
    jmp .mix
.single:
    vmovd xmm0,[rcx]
    mov eax,1
.mix:
    vpshufb xmm1,xmm0,[checkerShuffle]
    vpmovzxbw ymm0,xmm0
    vpmovzxbw ymm1,xmm1
    vpmullw ymm0,ymm0,ymm1
    vpsubw ymm1,ymm4,ymm1
    vpmullw ymm1,ymm1,ymm2
    vpaddw ymm0,ymm0,ymm1
    vpaddw ymm0,ymm0,ymm5           ; t=C*A+bg*(255-A)+127
    vpsrlw ymm3,ymm0,8
    vpaddw ymm0,ymm0,ymm3
    vpbroadcastw ymm3,[checkerOne]
    vpaddw ymm0,ymm0,ymm3
    vpsrlw ymm0,ymm0,8             ; exact floor(t/255)
    vpackuswb ymm0,ymm0,ymm0
    vextracti128 xmm1,ymm0,1
    vpunpcklqdq xmm0,xmm0,xmm1
    vpor xmm0,xmm0,[checkerAlpha4] ; DDB is opaque
    cmp eax,4
    jne .storesingle
    vmovdqu [r9],xmm0
    jmp .advance
.storesingle:
    vmovd [r9],xmm0
.advance:
    lea rcx,[rcx+rax*4]
    lea r9,[r9+rax*4]
    add r11d,eax
    cmp r11d,edx
    jb .pix
    inc r10d
    cmp r10d,r8d
    jb .row
    pop rax
    vzeroupper
    ret
